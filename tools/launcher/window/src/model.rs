//! Everything the window knows, what a press or a piece of news changes in it, and the texts that follow.
//! It draws nothing and starts nothing: what is to be done comes back as effects.

use launcher_core::Error;
use launcher_core::data::{NAME_BYTES, read_player_name};
use launcher_core::feed::Listing;
use launcher_core::install::Progress;
use launcher_core::launch::{Target, Waiting};
use launcher_core::query::{BadAddress, read_address, read_friend};

use crate::field::{Edit, Field};
use crate::notes::Note;

/// A host name is 253 letters at most.
const ADDRESS_BYTES: usize = 260;

pub type JobId = u32;

/// What can be pressed or typed into.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Id {
    Join,
    Open,
    Host,
    Code,
    CodeJoin,
    Name,
    Address,
    Done,
    Act,
    Server,
    Saves,
    Credits,
    ScrollUp,
    ScrollDown,
    Thumb,
    Track,
}

/// What the app does after a press or a piece of news.
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Effect {
    Play(JobId, Target),
    Update(JobId),
    /// Followed by `take_saved`, or by `take_problem` when this PC refuses.
    Save(Answers),
    AskGameToQuit,
    OpenSaves,
    OpenLog,
    /// Start the new launcher in place of this one, with this still pressed.
    Restart(Option<Target>),
}

/// What was typed in place of the buttons.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Answers {
    /// None where only the server was asked for.
    pub name: Option<String>,
    pub server: Option<String>,
}

/// What the button in the bar does.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Act {
    TryAgain,
    OpenLog,
    CloseAndJoin,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Trouble {
    NoConnection,
    Busy,
    Damaged { release: Option<u32> },
    DiskFull { needed: u64, release: Option<u32> },
    LauncherBroken,
    NeedsNewerLauncher,
    NoRelease,
    ServerRunsOther,
    GameBroken,
    GameOpen,
    Other(String),
}

impl From<&Error> for Trouble {
    fn from(error: &Error) -> Self {
        match error {
            Error::OutOfReach(_) => Self::NoConnection,
            Error::Busy => Self::Busy,
            Error::Damaged(_) | Error::Gone => Self::Damaged { release: None },
            Error::DiskFull { needed, .. } => Self::DiskFull { needed: *needed, release: None },
            Error::UpdateFailed => Self::LauncherBroken,
            Error::NeedsNewerProgram => Self::NeedsNewerLauncher,
            Error::NothingInstalled => Self::NoRelease,
            Error::ServerRunsOther(_) => Self::ServerRunsOther,
            Error::GameBroken => Self::GameBroken,
            Error::GameOpen => Self::GameOpen,
            Error::File { path, source } => {
                let name = path.file_name().unwrap_or(path.as_os_str()).to_string_lossy();
                Self::Other(format!("Cannot use {name}, {source}"))
            }
            Error::NeedsName | Error::NoServer | Error::Stopped => Self::Other(error.to_string()),
        }
    }
}

impl Trouble {
    /// Name the release it came with, where that is told.
    pub fn with(self, release: Option<u32>) -> Self {
        match self {
            Self::Damaged { .. } => Self::Damaged { release },
            Self::DiskFull { needed, .. } => Self::DiskFull { needed, release },
            other => other,
        }
    }

    /// Over as soon as GitHub lists a release.
    fn is_about_reach(&self) -> bool {
        matches!(self, Self::NoConnection | Self::Busy | Self::NoRelease | Self::ServerRunsOther)
    }

    /// Over as soon as a new release is here.
    fn is_about_download(&self) -> bool {
        self.is_about_reach() || matches!(self, Self::Damaged { .. } | Self::DiskFull { .. })
    }
}

/// What the jobs and the two looks tell.
#[derive(Clone, Debug)]
pub enum News {
    Update(JobId, UpdateNews),
    Play(JobId, PlayNews),
    GameOpen(bool),
    Server(ServerLook),
}

#[derive(Clone, Debug)]
pub enum UpdateNews {
    Step(StepNews),
    NewLauncher,
    Done(u32),
    Failed(Trouble),
}

#[derive(Clone, Debug)]
pub enum PlayNews {
    Step(StepNews),
    NewLauncher,
    Failed(Trouble),
    /// The game is up.
    Started,
    /// The server left the open game behind, with the number of its release when one has it, or is back on it.
    Moved(Option<Moved>),
    Ended,
}

pub type Moved = Option<u32>;

/// `launch::Step` in a form that outlives it.
#[derive(Clone, Debug)]
pub enum StepNews {
    WithoutFeed(Trouble),
    Downloading(Progress),
    Listed(Listing),
    UpdatingLauncher(Progress),
    Waiting(Waiting),
    LacksSets(Vec<String>),
    Starting(u32),
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct ServerLook {
    pub address: String,
    pub state: LookState,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum LookState {
    NotFound,
    Off,
    Starting,
    Up {
        players: u8,
        players_max: u8,
        /// The release it runs, when one that came out lately has its game and sets.
        release: Option<u32>,
    },
}

/// What a job downloads. It goes with its job, so a cancelled one leaves nothing under way.
#[derive(Clone, Debug, Default)]
pub struct Load {
    pub game: Option<Progress>,
    pub launcher: Option<Progress>,
}

#[derive(Clone, Debug)]
pub struct Update {
    pub job: JobId,
    pub load: Load,
}

#[derive(Clone, Debug)]
pub struct Play {
    pub job: JobId,
    pub target: Target,
    pub load: Load,
    pub waiting: Option<Waiting>,
    pub lacks: Option<Vec<String>>,
    pub starting: Option<u32>,
}

/// An open game, started by this window when it has a job.
#[derive(Clone, Debug, Default)]
pub struct Game {
    pub job: Option<JobId>,
    pub target: Option<Target>,
    pub lacks: Option<Vec<String>>,
    pub moved: Option<Moved>,
    /// Asked to quit, to start this after it.
    pub after: Option<Target>,
}

/// What the left window asks for in place of its buttons.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Asking {
    /// The name and the server, before anything else.
    First,
    Server,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Press {
    Up,
    In,
    Off,
}

#[derive(Clone, Debug, PartialEq)]
pub struct Bar {
    pub text: String,
    pub problem: bool,
    /// How much of a download is done, from 0 to 1.
    pub part: Option<f32>,
    pub act: Option<Act>,
}

pub struct Line {
    pub text: String,
    pub problem: bool,
}

#[derive(Debug)]
pub struct Model {
    pub asking: Option<Asking>,
    pub credits: bool,
    pub name: Field,
    pub address: Field,
    pub code: Field,
    pub bad_address: Option<BadAddress>,
    pub server: Option<String>,
    pub look: Option<ServerLook>,
    pub notes: Vec<Note>,
    /// The newest release known to be out.
    pub latest: Option<u32>,
    /// The newest release here.
    pub installed: Option<u32>,
    pub update: Option<Update>,
    pub feed_trouble: Option<Trouble>,
    pub play: Option<Play>,
    pub play_trouble: Option<(Target, Trouble)>,
    pub game: Option<Game>,
    /// What this PC refused at the last press.
    pub refused: Option<Trouble>,
    pub new_launcher: bool,
    /// To be pressed as soon as that can be, here or in the new launcher.
    pub wanted: Option<Target>,
    jobs: JobId,
}

/// What is on disk when the window opens.
pub struct Found {
    pub name: Option<String>,
    pub server: Option<String>,
    pub installed: Option<u32>,
    pub listing: Listing,
}

impl Model {
    /// Args:
    ///     wanted: A button to press.
    ///     code: What the field for a friend's game holds, else the friend in `wanted`.
    pub fn new(found: Found, wanted: Option<Target>, code: Option<&str>) -> Self {
        let friend = match &wanted {
            Some(Target::Friend(friend)) => friend.as_str(),
            _ => "",
        };
        let mut model = Self {
            asking: found.name.is_none().then_some(Asking::First),
            credits: false,
            name: Field::new(&found.name.unwrap_or_default(), NAME_BYTES),
            address: Field::new(found.server.as_deref().unwrap_or_default(), ADDRESS_BYTES),
            code: Field::new(code.unwrap_or(friend), ADDRESS_BYTES),
            bad_address: None,
            server: found.server,
            look: None,
            notes: Vec::new(),
            latest: None,
            installed: found.installed,
            update: None,
            feed_trouble: None,
            play: None,
            play_trouble: None,
            game: None,
            refused: None,
            new_launcher: false,
            wanted,
            jobs: 0,
        };
        model.take_listing(&found.listing);
        model
    }

    /// Look for a new release, unless a look is running.
    pub fn start_update(&mut self) -> Vec<Effect> {
        if self.update.is_some() {
            return Vec::new();
        }
        self.feed_trouble = None;
        let job = self.next_job();
        self.update = Some(Update { job, load: Load::default() });
        vec![Effect::Update(job)]
    }

    /// Start what was pressed before this window opened, once there is a name.
    pub fn start_wanted(&mut self) -> Vec<Effect> {
        if self.asking == Some(Asking::First) {
            return Vec::new();
        }
        match self.wanted.take() {
            Some(Target::Server) if self.server.is_none() => {
                self.wanted = Some(Target::Server);
                self.ask_for_server()
            }
            Some(target) => self.start_play(target),
            None => Vec::new(),
        }
    }

    /// Args:
    ///     cancel: Stops the running play job, and says no when its game starts already.
    pub fn press(&mut self, id: Id, cancel: &mut dyn FnMut() -> bool) -> Vec<Effect> {
        self.refused = None;
        match id {
            Id::Join if self.server.is_none() => self.ask_for_server(),
            Id::Join => self.press_target(id, Some(Target::Server), cancel),
            Id::Open => self.press_target(id, Some(Target::Menu), cancel),
            Id::Host => self.press_target(id, Some(Target::Host), cancel),
            Id::CodeJoin => self.press_target(id, self.friend().map(Target::Friend), cancel),
            Id::Done => self.take_answers(cancel),
            Id::Act => self.act(),
            Id::Server if self.asking.is_some() => {
                self.asking = None;
                if !self.new_launcher {
                    self.wanted = None;
                }
                self.drop_wanted_join();
                self.restart_if_free()
            }
            Id::Server => self.ask_for_server(),
            Id::Saves => vec![Effect::OpenSaves],
            Id::Credits => {
                self.credits = !self.credits;
                Vec::new()
            }
            Id::Code | Id::Name | Id::Address | Id::ScrollUp | Id::ScrollDown | Id::Thumb | Id::Track => Vec::new(),
        }
    }

    pub fn take(&mut self, news: News) -> Vec<Effect> {
        let mut effects = self.take_news(news);
        effects.extend(self.catch_up());
        effects
    }

    /// A press can find out about a release that came out since the last update.
    fn catch_up(&mut self) -> Vec<Effect> {
        let is_behind = self.latest > self.installed;
        // A failed update always leaves a trouble, so this starts none over and over.
        if is_behind && self.feed_trouble.is_none() && !self.new_launcher { self.start_update() } else { Vec::new() }
    }

    fn take_news(&mut self, news: News) -> Vec<Effect> {
        match news {
            News::Update(job, news) if self.update.as_ref().is_some_and(|update| update.job == job) => {
                self.take_update(news)
            }
            News::Play(job, news) if self.play.as_ref().is_some_and(|play| play.job == job) => self.take_play(news),
            News::Play(job, news) if self.game.as_ref().is_some_and(|game| game.job == Some(job)) => {
                self.take_game(news)
            }
            News::Update(..) | News::Play(..) => Vec::new(),
            News::GameOpen(open) => {
                let ours = self.game.as_ref().is_some_and(|game| game.job.is_some());
                // A job about to start the game holds its lock for a moment too.
                if !ours && self.play.is_none() {
                    self.game = open.then(Game::default);
                }
                Vec::new()
            }
            News::Server(look) => {
                if self.server.as_ref() == Some(&look.address) {
                    self.look = Some(look);
                }
                Vec::new()
            }
        }
    }

    fn take_update(&mut self, news: UpdateNews) -> Vec<Effect> {
        let Some(mut update) = self.update.take() else {
            return Vec::new();
        };
        match news {
            UpdateNews::Step(step) => {
                self.take_step(step, &mut update.load);
                self.update = Some(update);
                return Vec::new();
            }
            UpdateNews::NewLauncher => self.new_launcher = true,
            UpdateNews::Done(release) => self.take_installed(release),
            UpdateNews::Failed(trouble) if self.is_told(&trouble) => {}
            UpdateNews::Failed(trouble) => self.feed_trouble = Some(trouble.with(self.release_in(&update.load))),
        }
        self.restart_if_free()
    }

    fn take_play(&mut self, news: PlayNews) -> Vec<Effect> {
        let Some(mut play) = self.play.take() else {
            return Vec::new();
        };
        match news {
            PlayNews::Step(step) => {
                // Any other step is past the wait.
                play.waiting = None;
                match self.take_step(step, &mut play.load) {
                    Some(StepNews::Waiting(waiting)) => play.waiting = Some(waiting),
                    Some(StepNews::LacksSets(sets)) => play.lacks = Some(sets),
                    Some(StepNews::Starting(release)) => {
                        self.take_installed(release);
                        play.starting = Some(release);
                        play.load = Load::default();
                    }
                    _ => {}
                }
                self.play = Some(play);
            }
            PlayNews::Started => {
                self.game =
                    Some(Game { job: Some(play.job), target: Some(play.target), lacks: play.lacks, ..Game::default() });
            }
            PlayNews::NewLauncher => {
                self.new_launcher = true;
                self.wanted = Some(play.target);
            }
            PlayNews::Failed(Trouble::GameOpen) => self.game = Some(Game::default()),
            PlayNews::Failed(trouble) if self.is_told(&trouble) => {}
            PlayNews::Failed(trouble) => {
                let trouble = trouble.with(self.release_in(&play.load));
                self.play_trouble = Some((play.target, trouble));
            }
            PlayNews::Moved(_) | PlayNews::Ended => {}
        }
        self.restart_if_free()
    }

    fn take_game(&mut self, news: PlayNews) -> Vec<Effect> {
        let Some(game) = &mut self.game else {
            return Vec::new();
        };
        match news {
            PlayNews::Moved(moved) => {
                game.moved = moved;
                Vec::new()
            }
            PlayNews::Ended => {
                let after = game.after.take();
                self.game = None;
                match after {
                    Some(target) => self.start_play(target),
                    None => self.restart_if_free(),
                }
            }
            _ => Vec::new(),
        }
    }

    /// Take what either job's step says about the feed and its download, and hand back the others.
    fn take_step(&mut self, step: StepNews, load: &mut Load) -> Option<StepNews> {
        match step {
            StepNews::WithoutFeed(trouble) => {
                self.feed_trouble = Some(trouble);
                *load = Load::default();
            }
            StepNews::Listed(listing) => {
                self.feed_trouble.take_if(|trouble| trouble.is_about_reach());
                self.play_trouble.take_if(|(_, trouble)| trouble.is_about_reach());
                self.take_listing(&listing);
            }
            StepNews::UpdatingLauncher(progress) => load.launcher = Some(progress),
            StepNews::Downloading(progress) => *load = Load { game: Some(progress), launcher: None },
            step => return Some(step),
        }
        None
    }

    /// The release a job was on when something went wrong.
    fn release_in(&self, load: &Load) -> Option<u32> {
        load.game.map(|progress| progress.release).or(self.latest)
    }

    /// Whether the bar already shows the cause, such as no network before "no release here".
    fn is_told(&self, trouble: &Trouble) -> bool {
        self.feed_trouble.is_some() && matches!(trouble, Trouble::NoRelease | Trouble::NeedsNewerLauncher)
    }

    fn take_installed(&mut self, release: u32) {
        let is_new = self.installed < Some(release);
        self.installed = self.installed.max(Some(release));
        if is_new {
            self.feed_trouble = None;
            self.play_trouble.take_if(|(_, trouble)| trouble.is_about_download());
        } else if self.installed >= self.latest {
            self.feed_trouble.take_if(|trouble| !trouble.is_about_reach());
        }
    }

    fn take_listing(&mut self, listing: &Listing) {
        self.latest = listing.latest().map(|release| release.number);
        self.notes = listing.releases.iter().map(Note::from).collect();
    }

    /// The new launcher opens with what is pressed here, but never over what someone types or a game that starts.
    fn restart_if_free(&mut self) -> Vec<Effect> {
        let starting = self.play.as_ref().is_some_and(|play| play.starting.is_some());
        if !self.new_launcher
            || starting
            || self.asking.is_some()
            || self.game.as_ref().is_some_and(|game| game.job.is_some())
        {
            return Vec::new();
        }
        let pressed = self.play.as_ref().map(|play| play.target.clone());
        vec![Effect::Restart(pressed.or_else(|| self.wanted.clone()))]
    }

    /// Args:
    ///     target: None for a code that is none, which can still end what an earlier one started.
    fn press_target(&mut self, id: Id, target: Option<Target>, cancel: &mut dyn FnMut() -> bool) -> Vec<Effect> {
        let is_held = self.pressed(id) == Press::In;
        if let Some(game) = &mut self.game {
            if is_held {
                game.after = None;
            }
            return Vec::new();
        }
        let is_new = target.is_some() && self.held() != target.as_ref();
        if !is_held && !is_new || self.play.is_some() && !cancel() {
            return Vec::new();
        }
        self.play = None;
        match target {
            Some(target) if is_new => self.start_play(target),
            _ => self.restart_if_free(),
        }
    }

    fn start_play(&mut self, target: Target) -> Vec<Effect> {
        self.play_trouble = None;
        if self.new_launcher {
            self.wanted = Some(target);
            return self.restart_if_free();
        }
        let job = self.next_job();
        let load = Load::default();
        self.play = Some(Play { job, target: target.clone(), load, waiting: None, lacks: None, starting: None });
        vec![Effect::Play(job, target)]
    }

    fn ask_for_server(&mut self) -> Vec<Effect> {
        self.asking = Some(Asking::Server);
        self.bad_address = None;
        self.address = Field::new(self.server.as_deref().unwrap_or_default(), ADDRESS_BYTES);
        // A new address goes over the old one.
        self.address.edit(Edit::MarkAll);
        Vec::new()
    }

    fn take_answers(&mut self, cancel: &mut dyn FnMut() -> bool) -> Vec<Effect> {
        let server = match read_address(&self.address.text()) {
            Ok(server) => server,
            Err(problem) => {
                self.bad_address = Some(problem);
                return Vec::new();
            }
        };
        self.bad_address = None;
        let name = read_player_name(&self.name.text()).filter(|_| self.asking == Some(Asking::First));
        if !self.can_finish() {
            return Vec::new();
        }
        let is_new = name.is_some() || self.server != server;
        let answers = Answers { name, server };
        if is_new { vec![Effect::Save(answers)] } else { self.take_saved(answers.server, cancel) }
    }

    /// The answers are on disk, so the buttons come back.
    pub fn take_saved(&mut self, server: Option<String>, cancel: &mut dyn FnMut() -> bool) -> Vec<Effect> {
        if self.server != server {
            self.change_server(server, cancel);
        }
        self.asking = None;
        self.drop_wanted_join();
        if self.new_launcher { self.restart_if_free() } else { self.start_wanted() }
    }

    /// Turn a join that still waits to the new address. A game that is on the old one stays there, as a friend's.
    fn change_server(&mut self, server: Option<String>, cancel: &mut dyn FnMut() -> bool) {
        let old = std::mem::replace(&mut self.server, server).map(Target::Friend);
        self.look = None;
        self.play_trouble.take_if(|(target, _)| *target == Target::Server);
        let Some(old) = old else { return };
        if let Some(play) = self.play.as_mut().filter(|play| play.target == Target::Server) {
            if cancel() {
                self.play = None;
                self.wanted = Some(Target::Server);
            } else {
                play.target = old.clone();
            }
        }
        if let Some(game) = &mut self.game {
            if game.target == Some(Target::Server) {
                game.target = Some(old);
            }
            game.after.take_if(|after| *after == Target::Server && self.server.is_none());
        }
    }

    /// With no address given, there is nothing left to join.
    fn drop_wanted_join(&mut self) {
        if self.server.is_none() {
            self.wanted.take_if(|target| *target == Target::Server);
        }
    }

    fn act(&mut self) -> Vec<Effect> {
        match self.bar().act {
            Some(Act::TryAgain) => match self.play_trouble.take() {
                Some((target, _)) => self.start_play(target),
                None => self.start_update(),
            },
            Some(Act::OpenLog) => vec![Effect::OpenLog],
            Some(Act::CloseAndJoin) => {
                if let Some(game) = &mut self.game {
                    game.after.clone_from(&game.target);
                }
                vec![Effect::AskGameToQuit]
            }
            None => Vec::new(),
        }
    }

    fn next_job(&mut self) -> JobId {
        self.jobs += 1;
        self.jobs
    }

    /// The friend's game in the code field, as an address or an invite code.
    fn friend(&self) -> Option<String> {
        read_friend(&self.code.text())
    }

    pub fn field(&self, id: Id) -> Option<&Field> {
        match id {
            Id::Name => Some(&self.name),
            Id::Address => Some(&self.address),
            Id::Code => Some(&self.code),
            _ => None,
        }
    }

    /// Change what is typed, and forget what was wrong with it before.
    pub fn change_field(&mut self, id: Id, change: impl FnOnce(&mut Field)) {
        let Some(field) = self.field_mut(id) else { return };
        let before = field.text();
        change(field);
        if id == Id::Address && field.text() != before {
            self.bad_address = None;
        }
    }

    /// Say what this PC refuses.
    pub fn take_problem(&mut self, problem: &Error) {
        if !matches!(problem, Error::UpdateFailed) {
            self.refused = Some(Trouble::from(problem));
            return;
        }
        // Only a restart says this, and then this launcher goes on.
        self.new_launcher = false;
        self.wanted = None;
        self.feed_trouble = Some(Trouble::LauncherBroken);
    }

    pub fn field_mut(&mut self, id: Id) -> Option<&mut Field> {
        match id {
            Id::Name => Some(&mut self.name),
            Id::Address => Some(&mut self.address),
            Id::Code => Some(&mut self.code),
            _ => None,
        }
    }

    /// The main button of the questions, off until there is a name.
    pub fn can_finish(&self) -> bool {
        self.asking != Some(Asking::First) || read_player_name(&self.name.text()).is_some()
    }

    /// What the held button is for.
    fn held(&self) -> Option<&Target> {
        let after = || self.game.as_ref()?.after.as_ref();
        self.play.as_ref().map(|play| &play.target).or_else(after)
    }

    pub fn pressed(&self, id: Id) -> Press {
        let id_in = self.held().map(|target| match target {
            Target::Server => Id::Join,
            Target::Friend(_) => Id::CodeJoin,
            Target::Menu => Id::Open,
            Target::Host => Id::Host,
        });
        // A game can still come while a look runs, so a press waits for it.
        let has_game = self.installed.is_some() || self.update.is_some() || self.play.is_some();
        let free = self.game.is_none() && self.launcher_load().is_none() && has_game;
        if id_in == Some(id) {
            Press::In
        } else if id == Id::Join && self.server.is_none() || free && (id != Id::CodeJoin || self.friend().is_some()) {
            Press::Up
        } else {
            Press::Off
        }
    }

    pub fn join_text(&self) -> &'static str {
        match self.pressed(Id::Join) {
            _ if self.server.is_none() => "Add server",
            Press::In => "Joins when ready",
            Press::Up | Press::Off => "Join server",
        }
    }

    pub fn open_text(&self) -> &'static str {
        if self.pressed(Id::Open) == Press::In { "Opens when ready" } else { "Open game" }
    }

    pub fn host_text(&self) -> &'static str {
        if self.pressed(Id::Host) == Press::In { "Opens when ready" } else { "Host a game" }
    }

    /// The line under Join server, about the server alone.
    pub fn server_line(&self) -> Line {
        let problem = |text: &str| Line { text: text.to_owned(), problem: true };
        let fine = |text: &str| Line { text: text.to_owned(), problem: false };
        if self.installed.is_none() && self.update.is_none() {
            match self.feed_trouble {
                Some(Trouble::NoConnection) => return problem("No connection"),
                Some(Trouble::Busy) => return problem("GitHub is busy"),
                _ => {}
            }
        }
        if self.server.is_none() {
            return fine("");
        }
        if let Some(Game { target: Some(Target::Server), moved: Some(moved), .. }) = &self.game {
            return problem(&match moved {
                Some(release) => format!("Server moved to release {release}"),
                None => "Server has a new release".to_owned(),
            });
        }
        if let Some(Play { target: Target::Server, waiting: Some(Waiting::CompaniesFull), starting: None, .. }) =
            &self.play
        {
            return problem("Server has no company free");
        }
        match self.look.as_ref().map(|look| &look.state) {
            None => fine("Asking the server"),
            Some(LookState::NotFound) if self.feed_trouble == Some(Trouble::NoConnection) => problem("No connection"),
            Some(LookState::NotFound) => problem("Server not found"),
            Some(LookState::Off) => problem("Server is off"),
            Some(LookState::Starting) => problem("Server is starting"),
            Some(LookState::Up { players, players_max, .. }) if players >= players_max => {
                problem(&format!("Server is full, {players} of {players_max}"))
            }
            Some(LookState::Up { players, release, .. }) => {
                let playing = if *players == 0 { "Nobody playing".to_owned() } else { format!("{players} playing") };
                match release {
                    Some(release) if Some(*release) != self.latest.max(self.installed) => {
                        fine(&format!("{playing} on release {release}"))
                    }
                    _ => fine(&playing),
                }
            }
        }
    }

    /// The line under the address field.
    pub fn address_line(&self) -> Line {
        let (text, problem) = match self.bad_address {
            None => ("", false),
            Some(BadAddress::InviteCode) => ("That is a friend's invite code", true),
            Some(BadAddress::Other) => ("That is not an address", true),
        };
        Line { text: text.to_owned(), problem }
    }

    /// How far the newer launcher is. Both jobs can wait for the same one, and only one of them moves then.
    fn launcher_load(&self) -> Option<&Progress> {
        let of_update = self.update.as_ref().and_then(|update| update.load.launcher.as_ref());
        let of_play = self.play.as_ref().and_then(|play| play.load.launcher.as_ref());
        of_update.into_iter().chain(of_play).max_by_key(|progress| progress.done)
    }

    /// The bar, about this PC alone.
    pub fn bar(&self) -> Bar {
        let say = |text: String| Bar { text, problem: false, part: None, act: None };
        let warn = |text: String, act: Option<Act>| Bar { text, problem: true, part: None, act };
        let load = |start: &str, progress: &Progress| {
            let part = Some(progress.done as f32 / progress.total as f32);
            let text = format!("{start} {} of {} MB", megabytes(progress.done), megabytes(progress.total));
            Bar { text, problem: false, part, act: None }
        };

        if let Some(trouble) = &self.refused {
            return warn(self.trouble_text(trouble), None);
        }
        if let Some(progress) = self.launcher_load().filter(|progress| progress.total > 0) {
            return load("Updating the launcher,", progress);
        }
        if let Some(Game { after: Some(_), .. }) = &self.game {
            return say("Waiting for the game to close".to_owned());
        }
        if let Some(Game { moved: Some(_), .. }) = &self.game {
            return warn("Close the game to join again".to_owned(), Some(Act::CloseAndJoin));
        }
        let of_play = self.play.as_ref().and_then(|play| play.load.game.as_ref());
        let of_update = self.update.as_ref().and_then(|update| update.load.game.as_ref());
        let mut downloads = of_play.into_iter().chain(of_update);
        if let Some(progress) = downloads.find(|progress| progress.total > 0) {
            return match &self.game {
                Some(_) => load("The game is open, downloading", progress),
                None => load(&format!("Downloading release {},", progress.release), progress),
            };
        }
        if let Some(game) = &self.game {
            return game
                .lacks
                .as_ref()
                .map_or_else(|| say("The game is open".to_owned()), |sets| warn(lacks_text(sets), None));
        }
        if let Some(play) = &self.play {
            if let Some(sets) = &play.lacks {
                return warn(lacks_text(sets), None);
            }
            if let Some(release) = play.starting {
                return say(format!("Starting release {release}"));
            }
            if let (Target::Friend(_), Some(waiting)) = (&play.target, play.waiting) {
                let text = match waiting {
                    Waiting::NotFound => "The friend's address is not found",
                    Waiting::Off => "The friend's game is off, joins once it is on",
                    Waiting::Starting => "The friend's game is starting, joins after it",
                    Waiting::PlayersFull => "The friend's game is full, joins once it can",
                    Waiting::CompaniesFull => "The friend's game has no company free",
                };
                return warn(text.to_owned(), None);
            }
        }
        if let Some((_, trouble)) = &self.play_trouble {
            let act = if *trouble == Trouble::GameBroken { Act::OpenLog } else { Act::TryAgain };
            return warn(self.trouble_text(trouble), Some(act));
        }
        match (self.installed, &self.feed_trouble) {
            (None, Some(Trouble::NoConnection | Trouble::Busy)) if self.update.is_none() => {
                warn("The game is not downloaded yet".to_owned(), Some(Act::TryAgain))
            }
            (_, Some(trouble)) if self.update.is_none() => warn(self.trouble_text(trouble), Some(Act::TryAgain)),
            (Some(release), _) if self.update.is_some() => say(format!("Release {release}, looking for a newer one")),
            (Some(release), _) => say(format!("Release {release}, up to date")),
            (None, _) => say("Looking for the latest release".to_owned()),
        }
    }

    fn trouble_text(&self, trouble: &Trouble) -> String {
        let plays = self.installed.map(|release| format!(", plays release {release}")).unwrap_or_default();
        let room = |release: &Option<u32>| release.map(|release| format!(" for release {release}")).unwrap_or_default();
        match trouble {
            Trouble::NoConnection => format!("No connection{plays}"),
            Trouble::Busy => format!("GitHub is busy{plays}"),
            Trouble::Damaged { release: None } => "A release did not download whole".to_owned(),
            Trouble::Damaged { release: Some(release) } => format!("Release {release} did not download whole"),
            Trouble::DiskFull { needed: 0, release } => format!("Disk full, no room{}", room(release)),
            Trouble::DiskFull { needed, release } => {
                format!("Disk full, free {} MB{}", megabytes(*needed).max(1), room(release))
            }
            Trouble::LauncherBroken => "The new launcher does not run".to_owned(),
            Trouble::NeedsNewerLauncher => "The release needs a newer launcher".to_owned(),
            Trouble::NoRelease => "No release is out yet".to_owned(),
            Trouble::ServerRunsOther => "No connection for the server's release".to_owned(),
            Trouble::GameBroken => "The game does not start".to_owned(),
            Trouble::GameOpen => "The game is open".to_owned(),
            Trouble::Other(text) => text.clone(),
        }
    }
}

fn megabytes(bytes: u64) -> u64 {
    (bytes + 500_000) / 1_000_000
}

fn lacks_text(sets: &[String]) -> String {
    match sets {
        [] => "The server runs a game no release has".to_owned(),
        [set] => format!("The server has {set}"),
        [set, others @ ..] => format!("The server has {set} and {} more", others.len()),
    }
}
