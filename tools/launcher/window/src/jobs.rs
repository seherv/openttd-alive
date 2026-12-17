//! The threads that work while the window stays quick: one that updates, one for the button pressed, and two that look.

use std::sync::atomic::{AtomicBool, AtomicU8, Ordering};
use std::sync::mpsc::{self, RecvTimeoutError, Sender};
use std::sync::{Arc, Mutex, PoisonError};
use std::thread::{self, JoinHandle};
use std::time::{Duration, Instant};

use launcher_core::Error;
use launcher_core::launch::{Check, Launcher, Outcome, Started, Step, Target};
use launcher_core::query::{self, ServerInfo, ServerState};
use launcher_core::start::ask_to_quit;

use crate::model::{JobId, LookState, News, PlayNews, ServerLook, StepNews, Trouble, UpdateNews};

const SERVER_LOOK: Duration = Duration::from_secs(5);
const GAME_LOOK: Duration = Duration::from_secs(2);
const CHILD_LOOK: Duration = Duration::from_millis(200);
/// GitHub answers 60 questions an hour, so a server on a game of its own is not asked about at every look.
const NAME_AGAIN: Duration = Duration::from_secs(10 * 60);
const NAME_AFTER_TROUBLE: Duration = Duration::from_secs(5 * 60);

const RUNS: u8 = 0;
const CANCELLED: u8 = 1;
/// The game starts, which nothing stops any more.
const STARTS: u8 = 2;

type Tell = Arc<dyn Fn(News) + Send + Sync>;

pub struct Jobs {
    launcher: Arc<Launcher>,
    names: Arc<ReleaseNames>,
    tell: Tell,
    play: Option<Play>,
    ask: Sender<Option<String>>,
}

struct Play {
    stage: Arc<AtomicU8>,
    quit: Arc<AtomicBool>,
    thread: JoinHandle<()>,
}

impl Jobs {
    /// Args:
    ///     tell: Takes news from any thread.
    pub fn new(launcher: Arc<Launcher>, tell: Tell) -> Self {
        let (ask, asked) = mpsc::channel();
        let names = Arc::new(ReleaseNames::new(Arc::clone(&launcher)));
        let look = (Arc::clone(&names), Arc::clone(&tell));
        thread::spawn(move || look_at_server(&look.0, &asked, &look.1));
        let look = (Arc::clone(&launcher), Arc::clone(&tell));
        thread::spawn(move || {
            loop {
                if let Ok(open) = look.0.folder.game_open() {
                    look.1(News::GameOpen(open));
                }
                thread::sleep(GAME_LOOK);
            }
        });
        Self { launcher, names, tell, play: None, ask }
    }

    /// Look at this server from now on, the first time at once.
    pub fn ask(&self, server: Option<String>) {
        // The look ends with the program alone.
        let _ = self.ask.send(server);
    }

    pub fn update(&self, job: JobId) {
        let (launcher, tell) = (Arc::clone(&self.launcher), Arc::clone(&self.tell));
        thread::spawn(move || {
            let mut listener = |step: Step| {
                tell(News::Update(job, UpdateNews::Step(StepNews::from(step))));
                true
            };
            let done = match launcher.check(&mut listener) {
                Ok(Check::NewLauncher) => Ok(UpdateNews::NewLauncher),
                Ok(Check::UpToDate(checked)) => {
                    launcher.latest(&checked, &mut listener).map(|release| UpdateNews::Done(release.head.number))
                }
                Err(error) => Err(error),
            };
            tell(News::Update(job, done.unwrap_or_else(|error| UpdateNews::Failed(Trouble::from(&error)))));
        });
    }

    /// Start what a button is for. Only after `cancel` said yes, or after the last one ended.
    pub fn play(&mut self, job: JobId, target: Target) {
        let before = self.play.take();
        let (names, tell) = (Arc::clone(&self.names), Arc::clone(&self.tell));
        let (stage, quit) = (Arc::new(AtomicU8::new(RUNS)), Arc::new(AtomicBool::new(false)));
        let (my_stage, my_quit) = (Arc::clone(&stage), Arc::clone(&quit));
        let thread = thread::spawn(move || {
            // A cancelled one can still be in the middle of a file.
            if let Some(before) = before {
                let _ = before.thread.join();
            }
            // This press can be cancelled too while it waits for the one before.
            if my_stage.load(Ordering::SeqCst) == CANCELLED {
                return;
            }
            play(&names, &target, &my_stage, &my_quit, &|news| tell(News::Play(job, news)));
        });
        self.play = Some(Play { stage, quit, thread });
    }

    /// Stop what the pressed button does, unless its game starts already.
    pub fn cancel(&self) -> bool {
        let Some(play) = &self.play else { return true };
        play.stage.compare_exchange(RUNS, CANCELLED, Ordering::SeqCst, Ordering::SeqCst).is_ok()
    }

    pub fn ask_game_to_quit(&self) {
        if let Some(play) = &self.play {
            play.quit.store(true, Ordering::SeqCst);
        }
    }
}

fn play(names: &ReleaseNames, target: &Target, stage: &AtomicU8, quit: &AtomicBool, tell: &(dyn Fn(PlayNews) + Sync)) {
    let mut listener = |step: Step| {
        let goes_on = if matches!(step, Step::Starting(_)) {
            stage.compare_exchange(RUNS, STARTS, Ordering::SeqCst, Ordering::SeqCst).is_ok()
        } else {
            stage.load(Ordering::SeqCst) != CANCELLED
        };
        if goes_on {
            tell(PlayNews::Step(StepNews::from(step)));
        }
        goes_on
    };
    match names.launcher.play(target, &mut listener) {
        Ok(Outcome::Started(started)) => {
            tell(PlayNews::Started);
            watch(names, *started, quit, tell);
        }
        Ok(Outcome::NewLauncher) => tell(PlayNews::NewLauncher),
        Err(Error::Stopped) => {}
        Err(error) => tell(PlayNews::Failed(Trouble::from(&error))),
    }
}

/// Stay with the open game until it ends, beside a look at whether its server moves on.
fn watch(names: &ReleaseNames, started: Started, quit: &AtomicBool, tell: &(dyn Fn(PlayNews) + Sync)) {
    let Started { mut game, release, joined } = started;
    thread::scope(|scope| {
        let (ended, has_ended) = mpsc::channel::<()>();
        if let Some(joined) = &joined {
            scope.spawn(move || {
                while has_ended.recv_timeout(SERVER_LOOK) == Err(RecvTimeoutError::Timeout) {
                    let moved = names.launcher.server_moved(joined, &release).map(|server| names.number(&server));
                    tell(PlayNews::Moved(moved));
                }
            });
        }
        while game.try_wait().is_ok_and(|status| status.is_none()) {
            if quit.swap(false, Ordering::SeqCst) {
                ask_to_quit(&game);
            }
            thread::sleep(CHILD_LOOK);
        }
        tell(PlayNews::Ended);
        drop(ended);
    });
}

fn look_at_server(names: &ReleaseNames, asked: &mpsc::Receiver<Option<String>>, tell: &Tell) {
    let mut server: Option<String> = None;
    loop {
        let news = if server.is_some() {
            asked.recv_timeout(SERVER_LOOK)
        } else {
            asked.recv().map_err(|_| RecvTimeoutError::Disconnected)
        };
        match news {
            Ok(new) => server = new,
            Err(RecvTimeoutError::Timeout) => {}
            Err(RecvTimeoutError::Disconnected) => return,
        }
        let Some(address) = &server else { continue };
        let state = match query::ask(address) {
            ServerState::NotFound => LookState::NotFound,
            ServerState::Off => LookState::Off,
            ServerState::Starting => LookState::Starting,
            ServerState::Up(server) => LookState::Up {
                players: server.players,
                players_max: server.players_max,
                release: names.number(&server),
            },
        };
        tell(News::Server(ServerLook { address: address.clone(), state }));
    }
}

/// Which release a server runs. GitHub can take long to say, so it is asked on a thread of its own and the answer kept.
struct ReleaseNames {
    launcher: Arc<Launcher>,
    named: Arc<Mutex<Vec<Named>>>,
}

struct Named {
    server: ServerInfo,
    number: Option<u32>,
    /// When to look for it again, None while a look runs and once it is found.
    again: Option<Instant>,
}

impl ReleaseNames {
    fn new(launcher: Arc<Launcher>) -> Self {
        Self { launcher, named: Arc::default() }
    }

    /// What is known by now. The first call for a game starts the look that a later one gets the answer of.
    fn number(&self, server: &ServerInfo) -> Option<u32> {
        let mut all = self.named.lock().unwrap_or_else(PoisonError::into_inner);
        if let Some(named) = all.iter_mut().find(|named| named.server.same_game(server)) {
            let is_time = named.again.take_if(|again| *again <= Instant::now()).is_some();
            if !is_time {
                return named.number;
            }
        } else {
            all.push(Named { server: server.clone(), number: None, again: None });
        }
        let (launcher, named, server) = (Arc::clone(&self.launcher), Arc::clone(&self.named), server.clone());
        thread::spawn(move || {
            let (number, wait) = match launcher.release_number(&server) {
                Ok(Some(number)) => (Some(number), None),
                Ok(None) => (None, Some(NAME_AGAIN)),
                Err(_) => (None, Some(NAME_AFTER_TROUBLE)),
            };
            let mut all = named.lock().unwrap_or_else(PoisonError::into_inner);
            if let Some(named) = all.iter_mut().find(|named| named.server.same_game(&server)) {
                named.number = number;
                named.again = wait.map(|wait| Instant::now() + wait);
            }
        });
        None
    }
}

impl From<Step<'_>> for StepNews {
    fn from(step: Step) -> Self {
        match step {
            Step::WithoutFeed { error, release } => Self::WithoutFeed(Trouble::from(error).with(release)),
            Step::Downloading(progress) => Self::Downloading(progress),
            Step::Listed(listing) => Self::Listed(listing.clone()),
            Step::UpdatingLauncher(progress) => Self::UpdatingLauncher(progress),
            Step::Waiting(waiting) => Self::Waiting(waiting),
            Step::LacksSets(sets) => Self::LacksSets(sets),
            Step::Starting(release) => Self::Starting(release),
        }
    }
}

#[cfg(test)]
mod tests {
    use std::fs;
    use std::io::{Read, Write};
    use std::net::{TcpListener, TcpStream};
    use std::path::PathBuf;

    use launcher_core::data::Data;
    use launcher_core::feed::{Feed, Listing};
    use launcher_core::install::Folder;
    use launcher_core::launch::Joined;
    use launcher_core::release::Release;
    use serde_json::json;

    use super::*;
    use crate::model::{Effect, Found, Model};

    /// A folder that goes with its test.
    struct Scratch(PathBuf);

    impl Scratch {
        fn new(name: &str) -> Self {
            Self(std::env::temp_dir().join(format!("launcher-{name}-{}", std::process::id())))
        }

        /// A launcher of someone with a name.
        fn launcher(&self, feed: String) -> Arc<Launcher> {
            let folder = Folder::open(self.0.clone()).unwrap();
            Data::new(&folder).set_player_name("Ana").unwrap();
            Arc::new(Launcher { feed: Feed::new(feed, folder.feed()), folder })
        }
    }

    impl Drop for Scratch {
        fn drop(&mut self) {
            let _ = fs::remove_dir_all(&self.0);
        }
    }

    /// Give every caller on a port of its own to `answer`.
    fn serve(answer: impl Fn(TcpStream) + Send + 'static) -> String {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let address = listener.local_addr().unwrap().to_string();
        thread::spawn(move || listener.incoming().flatten().for_each(answer));
        address
    }

    /// A game server with this revision and one set.
    fn game_server(revision: &'static str, md5: u8) -> String {
        serve(move |mut stream| {
            let _ = stream.read_exact(&mut [0; 3]);
            let sets = [&[1, 1, 2, 3, 4][..], &[md5; 16]].concat();
            let name = [b"name\0", revision.as_bytes(), &[0, 0, 8, 2]].concat();
            let body = [&[6, 7][..], &[0; 14], &sets, &[0; 8], &[15, 1, 10], &name].concat();
            let _ = stream.write_all(&(body.len() as u16 + 2).to_le_bytes());
            let _ = stream.write_all(&body);
        })
    }

    /// A GitHub with release 43 alone, whose own launcher it is too busy to send.
    fn github(core: u32) -> String {
        let url = serve(move |mut stream| {
            let mut asked = [0; 4096];
            let length = stream.read(&mut asked).unwrap_or(0);
            let asked = String::from_utf8_lossy(&asked[..length]);
            let here = format!("http://{}", stream.local_addr().unwrap());
            let asset =
                |id: u32, name: &str| json!({"id": id, "name": name, "browser_download_url": format!("{here}/{name}")});
            let assets = [asset(1, "release.json"), asset(2, "launcher")];
            let (status, body) = match asked.split(' ').nth(1).unwrap_or_default() {
                "/release.json" => (200, release_json(43, core, "game-g43")),
                "/launcher" => (429, String::new()),
                _ => (200, json!([{"tag_name": "r43", "assets": assets}]).to_string()),
            };
            let _ = write!(
                stream,
                "HTTP/1.1 {status} X\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{body}",
                body.len()
            );
        });
        format!("http://{url}")
    }

    /// Put a release's description where an installed one has it.
    fn install(launcher: &Launcher, number: u32, revision: &str) {
        let here = launcher.folder.release(number);
        fs::create_dir_all(&here).unwrap();
        fs::write(here.join("release.json"), release_json(number, 1, revision)).unwrap();
    }

    /// Jobs of this launcher, and the news they tell.
    fn jobs_of(launcher: Arc<Launcher>) -> (Jobs, mpsc::Receiver<News>) {
        let (tell, told) = mpsc::channel();
        (Jobs::new(launcher, Arc::new(move |news| drop(tell.send(news)))), told)
    }

    /// Run the window's jobs as `App` does, until none is left.
    fn run(model: &mut Model, jobs: &mut Jobs, told: &mpsc::Receiver<News>, mut effects: Vec<Effect>) -> Vec<News> {
        let mut all = Vec::new();
        loop {
            for effect in effects {
                match effect {
                    Effect::Update(job) => jobs.update(job),
                    Effect::Play(job, target) => jobs.play(job, target),
                    effect => panic!("{effect:?}"),
                }
            }
            if model.update.is_none() && model.play.is_none() {
                return all;
            }
            let news = told.recv_timeout(Duration::from_secs(10)).expect("an end of the jobs");
            effects = model.take(news.clone());
            all.push(news);
        }
    }

    fn release_json(number: u32, core: u32, revision: &str) -> String {
        let set = json!({"grfid": "04030201", "md5": "AA".repeat(16), "file": "peeps_trains.grf", "params": ""});
        let os = if cfg!(windows) { "windows" } else { "linux" };
        let program = json!({"kind": "launcher", "os": os, "asset": "launcher", "sha256": "ff", "size": 4_000_000});
        json!({"number": number, "core": core, "programs": [program], "revision": revision, "packs": [], "sets": [set]})
            .to_string()
    }

    fn up(address: &str) -> ServerInfo {
        let ServerState::Up(server) = query::ask(address) else { panic!("{address} is not up") };
        server
    }

    #[test]
    fn a_server_moved_only_when_its_game_changed() {
        let scratch = Scratch::new("moved");
        let launcher = scratch.launcher("http://127.0.0.1:1".to_owned());
        let playing = Release::read(release_json(42, 1, "game-g42").as_bytes()).unwrap();
        let own_set = game_server("game-g42", 0xbb);
        let moved = |address: &str| {
            let joined = Joined { address: address.to_owned(), server: up(&own_set) };
            launcher.server_moved(&joined, &playing).is_some()
        };
        assert!(!moved(&own_set), "its sets are none of ours, as they were at the join");
        assert!(moved(&game_server("game-g43", 0xbb)));
        assert!(!moved(&game_server("game-g42", 0xaa)), "the open game can join it again");
    }

    #[test]
    fn the_look_at_a_server_never_waits_for_github() {
        let scratch = Scratch::new("look");
        let silent = TcpListener::bind("127.0.0.1:0").unwrap();
        let launcher = scratch.launcher(format!("http://{}", silent.local_addr().unwrap()));
        let (tell, told) = mpsc::channel();
        let tell = move |news| {
            if let News::Server(look) = news {
                let _ = tell.send(look);
            }
        };
        let jobs = Jobs::new(launcher, Arc::new(tell));
        for md5 in [0xbb, 0xcc] {
            let address = game_server("game-g43", md5);
            jobs.ask(Some(address.clone()));
            let look = told.recv_timeout(Duration::from_secs(3)).expect("an answer before GitHub's");
            let state = LookState::Up { players: 2, players_max: 8, release: None };
            assert_eq!(look, ServerLook { address, state });
        }
    }

    #[test]
    fn a_release_is_named_at_a_later_look() {
        let scratch = Scratch::new("names");
        let names = ReleaseNames::new(scratch.launcher(github(1)));
        let server = up(&game_server("game-g43", 0xaa));
        assert_eq!(names.number(&server), None);
        let until = Instant::now() + Duration::from_secs(10);
        while names.number(&server).is_none() && Instant::now() < until {
            thread::sleep(Duration::from_millis(20));
        }
        assert_eq!(names.number(&server), Some(43));
    }

    #[test]
    fn a_newer_launcher_that_does_not_come_leaves_the_real_reason() {
        for (installed, bar) in
            [(Some(42), "GitHub is busy, plays release 42"), (None, "The game is not downloaded yet")]
        {
            let scratch = Scratch::new(if installed.is_some() { "busy" } else { "busy-empty" });
            let launcher = scratch.launcher(github(u32::MAX));
            if let Some(number) = installed {
                install(&launcher, number, "game-g42");
            }
            let (mut jobs, told) = jobs_of(launcher);
            let found = Found { name: Some("Ana".to_owned()), server: None, installed, listing: Listing::default() };
            let mut model = Model::new(found, None, None);
            let effects = model.start_update();
            run(&mut model, &mut jobs, &told, effects);
            assert_eq!(model.bar().text, bar);
        }
    }

    #[test]
    fn a_server_on_a_release_for_a_newer_launcher_gets_no_older_game() {
        let scratch = Scratch::new("newer");
        let launcher = scratch.launcher(github(u32::MAX));
        install(&launcher, 42, "game-g42");
        let server = game_server("game-g43", 0xaa);
        launcher.set_server(Some(&server)).unwrap();
        let name = Some("Ana".to_owned());
        let found = Found { name, server: Some(server), installed: Some(42), listing: Listing::default() };
        let (mut jobs, told) = jobs_of(launcher);
        let mut model = Model::new(found, Some(Target::Server), None);
        let effects = model.start_wanted();
        for news in run(&mut model, &mut jobs, &told, effects) {
            let older = matches!(&news, News::Play(_, PlayNews::Step(StepNews::Starting(_) | StepNews::LacksSets(_))));
            assert!(!older, "{news:?}");
        }
        assert_eq!(model.bar().text, "GitHub is busy, plays release 42");
    }

    #[test]
    fn a_press_cancelled_while_it_waits_asks_github_nothing() {
        let asked = Arc::new(AtomicU8::new(0));
        let count = Arc::clone(&asked);
        let slow = serve(move |mut stream| {
            count.fetch_add(1, Ordering::SeqCst);
            let _ = stream.read(&mut [0; 4096]);
            thread::sleep(Duration::from_millis(500));
            let _ = stream.write_all(b"HTTP/1.1 200 X\r\nContent-Length: 2\r\nConnection: close\r\n\r\n[]");
        });
        let scratch = Scratch::new("cancelled");
        let (mut jobs, told) = jobs_of(scratch.launcher(format!("http://{slow}")));
        jobs.play(1, Target::Menu);
        while asked.load(Ordering::SeqCst) == 0 {
            thread::sleep(Duration::from_millis(10));
        }
        for job in 2..=5 {
            assert!(jobs.cancel());
            jobs.play(job, Target::Menu);
        }
        let is_end = |news: &News| matches!(news, News::Play(5, PlayNews::Failed(_)));
        while !is_end(&told.recv_timeout(Duration::from_secs(10)).expect("an end of the press")) {}
        assert_eq!(asked.load(Ordering::SeqCst), 2, "the first press and the last");
    }
}
