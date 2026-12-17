//! Which release runs which save, and what happens when one of them does not.

use std::ffi::OsStr;
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::Arc;
use std::sync::mpsc::{Receiver, RecvTimeoutError, Sender};
use std::time::{Duration, Instant, SystemTime};

use launcher_core::data::{Data, has_save_name, is_save};
use launcher_core::disk::{copy_whole, rename, with_suffix};
use launcher_core::error::At;
use launcher_core::feed::Feed;
use launcher_core::install::Folder;
use launcher_core::lock::Lock;
use launcher_core::query::{self, ServerInfo, ServerState};
use launcher_core::release::Release;
use launcher_core::{Error, Result};

use crate::game::Game;
use crate::settings::Settings;
use crate::state::State;
use crate::{Event, Found, Looked, minutes, say, show};

/// Lines of the game (`OnStartGame`, `SafeLoad`, `ConSave`, `SaveFileToDisk`).
const READY: &str = "World running, players can join";
const NOT_LOADED: &str = "Loading requested map failed";
const NOT_SAVED: [&str; 2] = ["Saving map failed", "Game save failed"];

const CRASHES: u32 = 3;
/// A release whose world ran this long is good, and its earlier crashes no longer count.
const PROVEN_MINUTES: u32 = 10;
const START_MINUTES: u32 = 10;
const SAVE_MINUTES: u32 = 2;
const FILE_CHECK: Duration = Duration::from_millis(200);
/// One for each release, so a world can still go back a few.
const UPDATE_SAVES_KEPT: usize = 5;
/// What `set_aside` puts after a save's name.
const BROKEN: &str = "broken";
const OF_RELEASE: &str = "release";

type Told<T> = std::result::Result<T, String>;

pub enum End {
    Stopped,
    NewProgram,
}

/// What comes after one run of a release.
enum Run {
    Next(Box<Release>),
    End(End),
}

impl From<Found> for Run {
    fn from(found: Found) -> Self {
        match found {
            Found::Release(release) => Self::Next(release),
            Found::NewProgram(_) => Self::End(End::NewProgram),
        }
    }
}

enum Heard {
    Line(String),
    GameEnded,
    StopAsked,
    /// `Host::looked` has what it brought.
    Looked,
    Time,
}

enum Up {
    Ready,
    NotLoaded,
    Died,
    StopAsked,
}

pub struct Host {
    folder: Folder,
    feed: Arc<Feed>,
    /// Asks for a look at the feed, with the releases to skip.
    looks: Sender<Vec<u32>>,
    sender: Sender<Event>,
    events: Receiver<Event>,
    lock: Lock,
    settings: Settings,
    state: State,
    /// The state on disk is older, since it could not be written.
    unwritten: bool,
    game: Option<Game>,
    crashes: u32,
    last_release: Option<u32>,
    /// The game died, so its files are read before it starts again.
    suspect: bool,
    /// The owner asked to stop. Kept, since a step that waits for something else hears it first.
    stopping: bool,
    /// What the last look brought, until something acts on it.
    looked: Option<Looked>,
    last_problem: String,
    /// Releases that could not be made ready, tried again after the next start of this program.
    waiting: Vec<u32>,
    /// The copy made of the save the owner named, until a world runs.
    given: Option<PathBuf>,
}

impl Host {
    /// None when the owner asks to stop while the last game still runs.
    pub fn new(
        folder: Folder,
        feed: Arc<Feed>,
        looks: Sender<Vec<u32>>,
        sender: Sender<Event>,
        events: Receiver<Event>,
    ) -> Told<Option<Self>> {
        let settings_path = folder.root.join("server.cfg");
        let settings = Settings::read(&settings_path)
            .map_err(told)?
            .map_err(|problem| format!("{}: {problem}", settings_path.display()))?;
        let Some(lock) = take_lock(&folder, &events)? else { return Ok(None) };
        let state = State::read(&folder.root.join("state.json"));
        Ok(Some(Self {
            folder,
            feed,
            looks,
            sender,
            events,
            lock,
            settings,
            state,
            unwritten: false,
            game: None,
            crashes: 0,
            last_release: None,
            suspect: false,
            stopping: false,
            looked: None,
            last_problem: String::new(),
            waiting: Vec::new(),
            given: None,
        }))
    }

    /// Copy in the save the owner names, unless the server has a world already.
    pub fn take_first_save(&mut self, save: &Path) -> Told<()> {
        if let Some(own) = self.data().saves().first() {
            say(&format!("{} is not used, the server goes on with {}", save.display(), own.display()));
            return Ok(());
        }
        let name = save.file_name().filter(|_| is_save(save));
        let name = name.ok_or_else(|| format!("{} is no save, a file whose name ends in .sav", save.display()))?;
        let folder = self.data().save_folder();
        fs::create_dir_all(&folder).at(&folder).map_err(told)?;
        let copy = folder.join(name);
        copy_whole(save, &copy).map_err(told)?;
        self.given = Some(copy);
        Ok(())
    }

    pub fn run(&mut self) -> Told<End> {
        self.check_port()?;
        self.ask_feed();
        let mut run = self.first_run()?;
        loop {
            match run {
                Run::Next(release) => run = self.host(&release)?,
                Run::End(end) => return Ok(end),
            }
        }
    }

    fn data(&self) -> Data<'_> {
        Data::new(&self.folder)
    }

    /// The release the world ran on goes on with it, with no wait for the feed. A newer one takes over once the world
    /// is up, so it gets a save that loads.
    fn first_run(&mut self) -> Told<Run> {
        let mut installed = self.folder.installed();
        installed.retain(|release| !self.skips(release.head.number));
        // During a trial the world last ran on the newest one.
        let had_world =
            |release: &&Release| self.state.fallback.is_some() || Some(release.head.number) == self.state.good;
        if let Some(release) = installed.iter().find(had_world).or(installed.first()) {
            return Ok(Run::Next(Box::new(release.clone())));
        }
        match self.await_look() {
            Some(looked) => looked.map(Run::from),
            None => Ok(Run::End(End::Stopped)),
        }
    }

    fn ask_feed(&self) {
        // The thread that looks lives as long as this one.
        let _ = self.looks.send([&self.state.skipped[..], &self.waiting].concat());
    }

    /// What the next look brings, or None when the owner asks to stop.
    fn await_look(&mut self) -> Option<Looked> {
        self.looked = None;
        while !self.stopping {
            self.hear(Instant::now() + minutes(60));
            match self.looked.take() {
                Some(Ok(found)) if self.skips(found.number()) => {}
                None => {}
                looked => return looked,
            }
        }
        None
    }

    fn skips(&self, number: u32) -> bool {
        self.state.skipped.contains(&number) || self.waiting.contains(&number)
    }

    /// The good release, when it is here and another one than this.
    fn good_instead_of(&self, number: u32) -> Option<Box<Release>> {
        let good = self.state.good.filter(|good| *good != number)?;
        self.folder.installed().into_iter().find(|release| release.head.number == good).map(Box::new)
    }

    /// Say what keeps updates away, once until something else does.
    fn tell_problem(&mut self, problem: String) {
        if problem != self.last_problem {
            say(&format!("no update now, {problem}"));
            self.last_problem = problem;
        }
    }

    fn host(&mut self, release: &Release) -> Told<Run> {
        let number = release.head.number;
        if self.last_release.replace(number) != Some(number) {
            self.crashes = 0;
        }
        self.mend(release);
        if let Err(problem) = self.prepare(release) {
            if self.state.good != Some(number) {
                return self.put_off(number, problem);
            }
            // As on a full disk. It still has the settings of its last start.
            say(&problem.to_string());
        }
        self.bring_up(release)
    }

    fn prepare(&mut self, release: &Release) -> Result<()> {
        let number = release.head.number;
        // One that came out while this one was on its way stays too. First, since the rest can need the room.
        let keep = |other: u32| Some(other) == self.state.good || (other >= number && !self.skips(other));
        self.folder.keep_only(keep, &self.lock);
        self.begin_trial(number)?;
        self.data().prepare(release)?;
        self.settings.apply(&self.data())
    }

    /// Set the good release's last save aside before another release runs on it.
    fn begin_trial(&mut self, number: u32) -> Result<()> {
        if self.state.good.is_none_or(|good| good == number) {
            self.state.fallback = None;
            self.keep_state();
            return Ok(());
        }
        if self.state.fallback.is_none()
            && let Some(newest) = self.data().saves().first()
        {
            let fallback = update_save(number);
            let path = self.data().save_folder().join(&fallback);
            if path != *newest {
                copy_whole(newest, &path)?;
            }
            self.state.fallback = Some(fallback);
        }
        self.write_state()
    }

    /// Leave a release that cannot be made ready and go on with the good one.
    fn put_off(&mut self, number: u32, problem: Error) -> Told<Run> {
        let Some(good) = self.good_instead_of(number) else { return Err(told(problem)) };
        say(&format!("{problem}, so release {number} waits until the next start of this program"));
        self.hand_back(number);
        self.waiting.push(number);
        self.ask_feed();
        Ok(Run::Next(good))
    }

    fn write_state(&self) -> Result<()> {
        self.state.write(&self.folder.root.join("state.json"))
    }

    /// Write the state, or try again each minute. A world that runs well does not stop for it.
    fn keep_state(&mut self) {
        let written = self.write_state();
        if let Err(problem) = &written
            && !self.unwritten
        {
            say(&problem.to_string());
        }
        self.unwritten = written.is_err();
    }

    /// Newest first. A release on trial goes back no further than the save it was given.
    fn saves_to_try(&self) -> Vec<PathBuf> {
        let mut saves = self.data().saves();
        if let Some(place) = self.fallback_place(&saves) {
            saves.truncate(place + 1);
        }
        saves
    }

    fn fallback_place(&self, saves: &[PathBuf]) -> Option<usize> {
        let fallback = self.data().save_folder().join(self.state.fallback.as_ref()?);
        saves.iter().position(|save| *save == fallback)
    }

    /// Bring the world up on the newest save that loads, then stay with it until it ends.
    fn bring_up(&mut self, release: &Release) -> Told<Run> {
        const GAME_DIES: &str = "the game does not start";
        let number = release.head.number;
        let mut saves = self.saves_to_try().into_iter();
        let mut save = saves.next();
        if save.is_none()
            && let Some(aside) = self.data().save_files().iter().find(|path| was_save(path))
        {
            return Err(format!(
                "no save is left but those set aside, such as {}, so the server stops",
                aside.display()
            ));
        }
        let mut failed: Vec<PathBuf> = Vec::new();
        let mut deaths = 0;
        let mut reason = "no save loads";
        loop {
            self.mend(release);
            if self.stopping {
                return Ok(Run::End(End::Stopped));
            }
            match &save {
                Some(save) => say(&format!("starting release {number} on {}", save.display())),
                None => say(&format!("starting release {number} on a new world")),
            }
            match self.start(number, save.as_deref())? {
                Up::Ready => {
                    for save in &failed {
                        set_aside(save, BROKEN);
                    }
                    self.given = None;
                    return self.stay(release);
                }
                Up::StopAsked => {
                    self.stop_game();
                    return Ok(Run::End(End::Stopped));
                }
                Up::NotLoaded => self.stop_game(),
                Up::Died => {
                    self.suspect = true;
                    deaths += 1;
                    if deaths < CRASHES {
                        say("the game ended before the world was up");
                        continue;
                    }
                    // One save can kill every game that loads it. When a second does, it is the game.
                    if reason == GAME_DIES {
                        return self.give_up(number, reason);
                    }
                    reason = GAME_DIES;
                }
            }
            let Some(bad) = save.take() else { return self.give_up(number, "the new world does not start") };
            say(&format!("{} does not load", bad.display()));
            failed.push(bad);
            deaths = 0;
            save = saves.next();
            if save.is_none() {
                return self.give_up(number, reason);
            }
        }
    }

    fn start(&mut self, number: u32, save: Option<&Path>) -> Told<Up> {
        match Game::start(&self.folder, number, save, &self.lock, self.sender.clone()) {
            Ok(game) => self.game = Some(game),
            Err(Error::GameBroken) => return Ok(Up::Died),
            Err(error) => return Err(told(error)),
        }
        Ok(self.wait_until_up())
    }

    /// Repair a release that lacks a file or whose game died.
    fn mend(&mut self, release: &Release) {
        let suspect = std::mem::take(&mut self.suspect);
        if !suspect && self.folder.looks_whole(release) {
            return;
        }
        let (folder, feed) = (self.folder.clone(), Arc::clone(&self.feed));
        let repaired = folder.repair(&feed, &feed.last_listing(), release, &mut |_| {
            self.hear(Instant::now());
            !self.stopping
        });
        match repaired {
            Ok(true) => say("some of its files were damaged and are replaced"),
            Ok(false) | Err(Error::Stopped) => {}
            Err(problem) => say(&format!("its files could not be repaired, {problem}")),
        }
    }

    /// A release on trial hands the world back to the good one. The good one makes way only for a newer one, which can
    /// hold the fix.
    fn give_up(&mut self, number: u32, reason: &str) -> Told<Run> {
        if self.state.fallback.is_some()
            && let Some(good) = self.good_instead_of(number)
        {
            say(&format!("{reason} in release {number}, back to release {}", good.head.number));
            self.hand_back(number);
            self.state.skipped.push(number);
            self.keep_state();
            self.ask_feed();
            return Ok(Run::Next(good));
        }
        say(&format!("{reason} in release {number}, so a newer one is looked for"));
        self.ask_feed();
        match self.await_look() {
            Some(Ok(found)) if found.number() > number => return Ok(found.into()),
            Some(_) => {}
            None => return Ok(Run::End(End::Stopped)),
        }
        // Left there, it will be taken for the server's own world at the next start.
        if let Some(copy) = self.given.take() {
            let _ = fs::remove_file(copy);
        }
        Err(format!("{reason}, so the server stops"))
    }

    /// Rename what a release on trial saved, so the good release's last save is the newest again.
    fn hand_back(&mut self, number: u32) {
        let saves = self.data().saves();
        // With that save gone, the good release tries them all, and takes the newest it can load.
        let newer = self.fallback_place(&saves).unwrap_or_default();
        for save in &saves[..newer] {
            set_aside(save, &format!("{OF_RELEASE}-{number}"));
        }
        self.state.fallback = None;
    }

    fn wait_until_up(&mut self) -> Up {
        let until = Instant::now() + minutes(START_MINUTES);
        loop {
            match self.hear(until) {
                Heard::Line(line) if line.contains(READY) => return Up::Ready,
                Heard::Line(line) if line.contains(NOT_LOADED) => return Up::NotLoaded,
                Heard::Line(_) | Heard::Looked => {}
                Heard::GameEnded => {
                    self.game = None;
                    return Up::Died;
                }
                Heard::StopAsked => return Up::StopAsked,
                Heard::Time => {
                    say("the world did not come up in time");
                    self.stop_game();
                    return Up::Died;
                }
            }
        }
    }

    /// The world is up: keep it so until the owner stops it, it crashes or a new release is ready.
    fn stay(&mut self, release: &Release) -> Told<Run> {
        let number = release.head.number;
        say(&format!("release {number} is up on port {}", self.settings.port));
        if self.state.good.is_none() {
            self.state.good = Some(number);
            self.keep_state();
        }
        let mut played = 0;
        let mut clock = self.clock();
        let mut next_minute = Instant::now() + minutes(1);
        loop {
            if Instant::now() >= next_minute {
                next_minute = Instant::now() + minutes(1);
                if self.unwritten {
                    self.keep_state();
                }
                // A world that stands still with nobody on says nothing about its release.
                if played < PROVEN_MINUTES {
                    let clock_before = std::mem::replace(&mut clock, self.clock());
                    played += u32::from(clock_before.is_some() && clock > clock_before);
                    if played == PROVEN_MINUTES {
                        self.call_it_good(number);
                    }
                }
            }
            match self.looked.take() {
                Some(Ok(found)) => {
                    let is_newer = found.number() > number && !self.skips(found.number());
                    if is_newer && let Some(run) = self.change_over(release, found)? {
                        return Ok(run);
                    }
                }
                Some(Err(problem)) => self.tell_problem(problem),
                None => {}
            }
            match self.hear(next_minute) {
                Heard::Line(_) | Heard::Looked | Heard::Time => {}
                Heard::StopAsked => {
                    self.save_and_stop();
                    return Ok(Run::End(End::Stopped));
                }
                Heard::GameEnded => return self.after_the_end(release),
            }
        }
    }

    fn call_it_good(&mut self, number: u32) {
        self.crashes = 0;
        self.state.good = Some(number);
        self.state.fallback = None;
        self.keep_state();
        let updates = self.data().saves().into_iter().filter(|path| is_update_save(path));
        for save in updates.skip(UPDATE_SAVES_KEPT) {
            let _ = fs::remove_file(save);
        }
    }

    /// The game ended with nobody asking here. A normal end is the owner's `quit` from inside it, anything else a crash.
    fn after_the_end(&mut self, release: &Release) -> Told<Run> {
        let status = self.game.take().and_then(Game::status);
        if status.is_some_and(|status| status.success()) {
            return Ok(Run::End(End::Stopped));
        }
        self.crashes += 1;
        self.suspect = true;
        if self.crashes >= CRASHES {
            return self.give_up(release.head.number, &format!("the game crashed {CRASHES} times in a row"));
        }
        say("the game crashed and starts again");
        self.ask_feed();
        Ok(Run::Next(Box::new(release.clone())))
    }

    /// Warn who plays, save, and stop the old game. None when it could not save, so it plays on.
    fn change_over(&mut self, from: &Release, found: Found) -> Told<Option<Run>> {
        let to = found.number();
        say(&format!("release {to} is ready"));
        if self.anyone_on() {
            self.type_line("say \"A new version is out. The server restarts with it in 1 minute.\"");
            if let Some(run) = self.wait_for_players(from)? {
                return Ok(Some(run));
            }
        }

        let save = update_save(to);
        let path = self.data().save_folder().join(&save);
        let written_before = modified(&path);
        self.type_line(&format!("save update-{to}"));
        let until = Instant::now() + minutes(SAVE_MINUTES);
        // The game says it saved before the file is written, or when it went to another folder. A whole file has the name.
        while modified(&path) == written_before {
            match self.hear(until.min(Instant::now() + FILE_CHECK)) {
                Heard::Line(line) if NOT_SAVED.iter().any(|failed| line.contains(failed)) => {
                    return Ok(self.stay_back(to));
                }
                Heard::Time if Instant::now() >= until => return Ok(self.stay_back(to)),
                Heard::Line(_) | Heard::Looked | Heard::Time => {}
                Heard::StopAsked => {
                    self.save_and_stop();
                    return Ok(Some(Run::End(End::Stopped)));
                }
                Heard::GameEnded => return self.after_the_end(from).map(Some),
            }
        }
        if self.state.fallback.is_none() {
            self.state.fallback = Some(save);
            if let Err(problem) = self.write_state() {
                say(&problem.to_string());
                self.state.fallback = None;
                return Ok(self.stay_back(to));
            }
        }
        self.stop_game();
        Ok(Some(if self.stopping { Run::End(End::Stopped) } else { found.into() }))
    }

    fn stay_back(&mut self, to: u32) -> Option<Run> {
        say(&format!("the world could not be saved, so release {to} waits"));
        self.type_line("say \"The restart is called off.\"");
        None
    }

    /// The minute between the warning and the restart.
    fn wait_for_players(&mut self, from: &Release) -> Told<Option<Run>> {
        let until = Instant::now() + minutes(1);
        loop {
            match self.hear(until) {
                Heard::Time => return Ok(None),
                Heard::Line(_) | Heard::Looked => {}
                Heard::StopAsked => {
                    self.save_and_stop();
                    return Ok(Some(Run::End(End::Stopped)));
                }
                Heard::GameEnded => return self.after_the_end(from).map(Some),
            }
        }
    }

    fn anyone_on(&self) -> bool {
        self.ask_game().is_none_or(|game| game.players > 0)
    }

    /// How long the world has run, which stands still while it is paused. None when the game does not answer.
    fn clock(&self) -> Option<u64> {
        self.ask_game().map(|game| game.ticks_played)
    }

    fn ask_game(&self) -> Option<ServerInfo> {
        match query::ask(&format!("127.0.0.1:{}", self.settings.port)) {
            ServerState::Up(game) => Some(game),
            ServerState::NotFound | ServerState::Off | ServerState::Starting => None,
        }
    }

    /// Stop for the owner, and say so when the game did not save on its way out.
    fn save_and_stop(&mut self) {
        let exit_save = self.data().save_folder().join("autosave/exit.sav");
        let written_before = modified(&exit_save);
        self.stop_game();
        if modified(&exit_save) == written_before {
            let last = self.data().saves().first().map_or("a new world".to_owned(), |save| save.display().to_string());
            say(&format!("the game did not save the world as it quit, so the next start goes on with {last}"));
        }
    }

    /// Let the game save and quit, and end it if it does not.
    fn stop_game(&mut self) {
        let Some(mut game) = self.game.take() else { return };
        game.type_line("quit");
        if !self.ended_in(minutes(SAVE_MINUTES)) {
            say("the game does not quit, so it is ended");
            game.ask_to_quit();
            if !self.ended_in(Duration::from_secs(20)) {
                game.kill();
                self.ended_in(Duration::from_secs(20));
            }
        }
        game.status();
    }

    fn ended_in(&mut self, time: Duration) -> bool {
        let until = Instant::now() + time;
        loop {
            match self.hear(until) {
                Heard::GameEnded => return true,
                Heard::Time => return false,
                Heard::Line(_) | Heard::StopAsked | Heard::Looked => {}
            }
        }
    }

    /// The next thing to act on. What the game prints is shown, and what the owner types goes to the game.
    fn hear(&mut self, until: Instant) -> Heard {
        loop {
            match self.events.recv_timeout(until.saturating_duration_since(Instant::now())) {
                Ok(Event::Line(line)) => {
                    show(&line);
                    return Heard::Line(line);
                }
                Ok(Event::Typed(line)) => self.type_line(&line),
                Ok(Event::StopAsked) => {
                    self.stopping = true;
                    return Heard::StopAsked;
                }
                Ok(Event::GameEnded) => return Heard::GameEnded,
                Ok(Event::Looked(looked)) => {
                    if looked.is_ok() {
                        self.last_problem.clear();
                    }
                    self.looked = Some(looked);
                    return Heard::Looked;
                }
                Err(RecvTimeoutError::Timeout | RecvTimeoutError::Disconnected) => return Heard::Time,
            }
        }
    }

    fn type_line(&mut self, line: &str) {
        if let Some(game) = &mut self.game {
            game.type_line(line);
        }
    }

    /// The game runs on with no network when another program has the port.
    fn check_port(&self) -> Told<()> {
        let port = self.settings.port;
        if !listened_on(port) {
            return Ok(());
        }
        let file = self.folder.root.join("server.cfg");
        Err(format!("port {port} is taken by another program, change it in {}", file.display()))
    }
}

/// Whether a program waits for connections on a port, from the kernel's own list. Trying to take the port also
/// fails for a minute after a server with players on it stopped.
fn listened_on(port: u16) -> bool {
    const LISTENING: &str = "0A";
    let local_end = format!(":{port:04X}");
    let is_listener = |line: &str| {
        let fields: Vec<&str> = line.split_whitespace().collect();
        matches!(fields[..], [_, local, _, LISTENING, ..] if local.ends_with(&local_end))
    };
    let tables = ["/proc/net/tcp", "/proc/net/tcp6"].map(|table| fs::read_to_string(table).unwrap_or_default());
    tables.iter().flat_map(|table| table.lines()).any(is_listener)
}

/// After a kill, the last game can still be saving in this folder. None when the owner asks to stop meanwhile.
fn take_lock(folder: &Folder, events: &Receiver<Event>) -> Told<Option<Lock>> {
    let until = Instant::now() + minutes(SAVE_MINUTES);
    let mut told_once = false;
    loop {
        if let Some(lock) = Lock::try_take(&folder.game_lock()).map_err(told)? {
            return Ok(Some(lock));
        }
        if Instant::now() > until {
            return Err(format!("another server runs in {}", folder.root.display()));
        }
        if !told_once {
            say("waiting for a game that still runs in this folder");
            told_once = true;
        }
        if let Ok(Event::StopAsked) = events.recv_timeout(Duration::from_millis(500)) {
            return Ok(None);
        }
    }
}

fn update_save(number: u32) -> String {
    format!("update-{number}.sav")
}

/// Whether this program asked for the save, and not the owner under a name of their own.
fn is_update_save(path: &Path) -> bool {
    let name = path.file_stem().and_then(OsStr::to_str);
    name.and_then(|name| name.strip_prefix("update-")).is_some_and(|number| number.parse::<u32>().is_ok())
}

/// Rename a save so no start tries it again, with a number when the name is taken.
fn set_aside(save: &Path, why: &str) {
    let numbered = (2..).map(|number| with_suffix(save, &format!("{why}-{number}")));
    let mut names = std::iter::once(with_suffix(save, why)).chain(numbered);
    let name = names.find(|name| !name.exists()).expect("the numbers do not end");
    match rename(save, &name).at(save) {
        Ok(()) => say(&format!("{} is now {}", save.display(), name.display())),
        Err(problem) => say(&problem.to_string()),
    }
}

/// Whether `set_aside` renamed this file. The game leaves odd names of its own after a kill.
fn was_save(path: &Path) -> bool {
    let reason = path.extension().and_then(OsStr::to_str).and_then(|ending| ending.split('-').next());
    reason.is_some_and(|reason| [BROKEN, OF_RELEASE].contains(&reason))
        && path.file_stem().is_some_and(|name| has_save_name(Path::new(name)))
}

fn modified(path: &Path) -> Option<SystemTime> {
    path.metadata().and_then(|metadata| metadata.modified()).ok()
}

fn told(error: Error) -> String {
    error.to_string()
}
