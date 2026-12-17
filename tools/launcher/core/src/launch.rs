//! What each of the launcher's buttons does, told to the window or the terminal step by step.

use std::collections::BTreeMap;
use std::fs;
use std::path::PathBuf;
use std::process::Child;
use std::time::Duration;

use crate::data::Data;
use crate::disk::write_whole;
use crate::error::{Error, Result};
use crate::feed::{Feed, Listing};
use crate::install::{Folder, Progress};
use crate::lock::Lock;
use crate::query::{self, ServerInfo, ServerState};
use crate::release::{ProgramKind, Release, SetId};
use crate::start::Opening;

/// How far back a server may be before friends stop looking for its release.
const RELEASES_SEARCHED: usize = 30;
const ASK_AGAIN: Duration = Duration::from_secs(5);
const STOP_CHECK: Duration = Duration::from_millis(250);

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Target {
    /// The one this player pasted the address of.
    Server,
    /// A friend's game, by address or invite code.
    Friend(String),
    Menu,
    Host,
}

#[derive(Debug)]
pub enum Step<'a> {
    /// The feed or a download failed, and what is installed goes on.
    WithoutFeed {
        error: &'a Error,
        /// The release it happened with, when there is one.
        release: Option<u32>,
    },
    Downloading(Progress),
    /// GitHub answered.
    Listed(&'a Listing),
    /// This launcher's own newer version downloads.
    UpdatingLauncher(Progress),
    Waiting(Waiting),
    /// No release has these sets of the server, so the game will say it cannot join.
    LacksSets(Vec<String>),
    /// The last step that can be stopped, with the release that starts.
    Starting(u32),
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Waiting {
    /// The name in its address leads nowhere.
    NotFound,
    Off,
    Starting,
    PlayersFull,
    CompaniesFull,
}

pub enum Outcome {
    Started(Box<Started>),
    /// A newer launcher is in place, to be started with `update::restart`.
    NewLauncher,
}

pub struct Started {
    pub game: Child,
    pub release: Release,
    /// None for an invite code too, since the server behind one cannot be asked.
    pub joined: Option<Joined>,
}

pub struct Joined {
    pub address: String,
    /// What it said when this release was picked for it.
    pub server: ServerInfo,
}

/// Hears each step and returns false to stop.
pub type Listener<'a> = dyn FnMut(Step) -> bool + 'a;

pub struct Launcher {
    pub folder: Folder,
    pub feed: Feed,
}

/// The latest state of the feed, or the last one known.
pub struct Checked {
    pub listing: Listing,
    reached: bool,
}

pub enum Check {
    UpToDate(Checked),
    NewLauncher,
}

impl Launcher {
    /// Read the feed and replace this launcher when a release brings a newer one.
    pub fn check(&self, listener: &mut Listener) -> Result<Check> {
        let listing = match self.feed.list() {
            Ok(listing) => listing,
            Err(error) => {
                go_on(listener, Step::WithoutFeed { error: &error, release: None })?;
                return Ok(Check::UpToDate(Checked { listing: self.feed.last_listing(), reached: false }));
            }
        };
        go_on(listener, Step::Listed(&listing))?;
        match self.replace_launcher(&listing, listener) {
            Err(Error::Stopped) => return Err(Error::Stopped),
            Ok(true) => return Ok(Check::NewLauncher),
            Ok(false) => {}
            Err(error) => {
                let release = listing.latest().map(|latest| latest.number);
                go_on(listener, Step::WithoutFeed { error: &error, release })?;
            }
        }
        Ok(Check::UpToDate(Checked { listing, reached: true }))
    }

    fn replace_launcher(&self, listing: &Listing, listener: &mut Listener) -> Result<bool> {
        let Some(latest) = listing.latest() else {
            return Ok(false);
        };
        let head = self.feed.head(latest)?;
        self.folder.update_program(&self.feed, listing, &head, ProgramKind::Launcher, &mut |progress| {
            listener(Step::UpdatingLauncher(progress))
        })
    }

    /// Install the latest release, or fall back on the newest one here when that fails.
    pub fn latest(&self, checked: &Checked, listener: &mut Listener) -> Result<Release> {
        let installed = self.folder.installed().into_iter().next();
        let Some(published) = checked.listing.latest().filter(|_| checked.reached) else {
            return installed.ok_or(Error::NothingInstalled);
        };
        let downloaded = self.feed.release(published).and_then(|release| {
            self.install(checked, &release, listener)?;
            Ok(release)
        });
        downloaded.or_else(|error| fall_back(installed, error, published.number, listener))
    }

    pub fn play(&self, target: &Target, listener: &mut Listener) -> Result<Outcome> {
        if Data::new(&self.folder).player_name().is_none() {
            return Err(Error::NeedsName);
        }
        if self.folder.game_open()? {
            return Err(Error::GameOpen);
        }
        let Check::UpToDate(mut checked) = self.check(listener)? else {
            return Ok(Outcome::NewLauncher);
        };

        let (opening, address) = match target {
            Target::Menu => (Opening::Menu, None),
            Target::Host => (Opening::HostWindow, None),
            Target::Friend(code) if code.starts_with('+') => (Opening::Server(code.clone()), None),
            Target::Friend(address) => (Opening::Server(address.clone()), Some(address.clone())),
            Target::Server => {
                let address = self.server().ok_or(Error::NoServer)?;
                (Opening::Server(address.clone()), Some(address))
            }
        };
        let (release, joined) = match address {
            Some(address) => {
                let (server, waited) = self.wait_for_room(&address, listener)?;
                if waited {
                    // The server can have moved on to a release that came out meanwhile.
                    let Check::UpToDate(checked_again) = self.check(listener)? else {
                        return Ok(Outcome::NewLauncher);
                    };
                    checked = checked_again;
                }
                (self.release_for(&checked, &server, listener)?, Some(Joined { address, server }))
            }
            None => (self.latest(&checked, listener)?, None),
        };
        self.tidy(&checked, release.head.number)?;

        if !self.folder.looks_whole(&release) {
            self.mend(&checked, &release, listener)?;
        }
        go_on(listener, Step::Starting(release.head.number))?;
        let game = match self.folder.start(&release, &opening) {
            Err(Error::GameBroken) if self.mend(&checked, &release, listener)? => {
                self.folder.start(&release, &opening)?
            }
            result => result?,
        };
        if let Some(Joined { address, .. }) = &joined {
            self.remember_joined(address, release.head.number);
        }
        Ok(Outcome::Started(Box::new(Started { game, release, joined })))
    }

    /// What the server someone plays on runs now, when it changed and their open game cannot join it again.
    pub fn server_moved(&self, joined: &Joined, playing: &Release) -> Option<ServerInfo> {
        match query::ask(&joined.address) {
            ServerState::Up(server) if !server.same_game(&joined.server) && !runs(playing, &server) => Some(server),
            _ => None,
        }
    }

    /// The number of the release a server runs, or None when none that came out lately has its game and sets.
    /// GitHub can take long to answer.
    pub fn release_number(&self, server: &ServerInfo) -> Result<Option<u32>> {
        if let Some(release) = self.folder.installed().iter().find(|release| runs(release, server)) {
            return Ok(Some(release.head.number));
        }
        let mut needs_newer = false;
        for published in self.feed.list()?.releases.iter().take(RELEASES_SEARCHED) {
            match self.feed.release(published) {
                Ok(release) if runs(&release, server) => return Ok(Some(published.number)),
                Err(error @ (Error::OutOfReach(_) | Error::Busy)) => return Err(error),
                Err(Error::NeedsNewerProgram) => needs_newer = true,
                _ => {}
            }
        }
        if needs_newer { Err(Error::NeedsNewerProgram) } else { Ok(None) }
    }

    /// The server this player joins, as they pasted it.
    pub fn server(&self) -> Option<String> {
        let text = fs::read_to_string(self.server_path()).ok()?;
        query::read_address(&text).ok().flatten()
    }

    pub fn set_server(&self, address: Option<&str>) -> Result<()> {
        write_whole(&self.server_path(), address.unwrap_or_default().as_bytes())
    }

    fn server_path(&self) -> PathBuf {
        self.folder.root.join("server.txt")
    }

    fn install(&self, checked: &Checked, release: &Release, listener: &mut Listener) -> Result<()> {
        self.folder
            .install(&self.feed, &checked.listing, release, &mut |progress| listener(Step::Downloading(progress)))
    }

    /// Repair a release and say whether that changed it. Without the feed it stays as it is, and can still run.
    fn mend(&self, checked: &Checked, release: &Release, listener: &mut Listener) -> Result<bool> {
        match self
            .folder
            .repair(&self.feed, &checked.listing, release, &mut |progress| listener(Step::Downloading(progress)))
        {
            Err(Error::Stopped) => Err(Error::Stopped),
            Err(error) => {
                let release = Some(release.head.number);
                go_on(listener, Step::WithoutFeed { error: &error, release }).map(|()| false)
            }
            done => done,
        }
    }

    /// Ask the server until it is up with a place free, and say whether that took a wait. A full company list does not
    /// stop a player who was there before.
    fn wait_for_room(&self, address: &str, listener: &mut Listener) -> Result<(ServerInfo, bool)> {
        let played_before = self.joined().contains_key(address);
        let mut waited = false;
        loop {
            let reason = match query::ask(address) {
                ServerState::NotFound => Waiting::NotFound,
                ServerState::Off => Waiting::Off,
                ServerState::Starting => Waiting::Starting,
                ServerState::Up(server) if server.players >= server.players_max => Waiting::PlayersFull,
                ServerState::Up(server) if server.companies >= server.companies_max && !played_before => {
                    Waiting::CompaniesFull
                }
                ServerState::Up(server) => return Ok((server, waited)),
            };
            waited = true;
            for _ in 0..ASK_AGAIN.div_duration_f32(STOP_CHECK) as u32 {
                go_on(listener, Step::Waiting(reason))?;
                std::thread::sleep(STOP_CHECK);
            }
        }
    }

    /// The newest release with the server's game and all of its sets, else the newest with its game, else the
    /// latest, where the game itself tells the player what does not match. An installed one stands in for a newer one
    /// that cannot be had.
    fn release_for(&self, checked: &Checked, server: &ServerInfo, listener: &mut Listener) -> Result<Release> {
        let installed = self.folder.installed();
        let here = installed.iter().find(|release| runs(release, server)).cloned();
        if !checked.reached {
            return here.ok_or_else(|| Error::ServerRunsOther(server.revision.clone()));
        }

        let newest_here = here.as_ref().map_or(0, |release| release.head.number);
        let searched = checked.listing.releases.iter().take(RELEASES_SEARCHED);
        let mut same_game = None;
        let mut needs_newer = false;
        let mut known = installed;
        for published in searched.filter(|published| published.number > newest_here) {
            let release = match self.feed.release(published) {
                Ok(release) => release,
                Err(Error::NeedsNewerProgram) => {
                    needs_newer = true;
                    continue;
                }
                // One bad release hides no other, and the server can run another.
                Err(error @ (Error::Damaged(_) | Error::Gone)) => {
                    go_on(listener, Step::WithoutFeed { error: &error, release: Some(published.number) })?;
                    continue;
                }
                Err(error) => return fall_back(here, error, published.number, listener),
            };
            if runs(&release, server) {
                let downloaded = self.install(checked, &release, listener).map(|()| release);
                return downloaded.or_else(|error| fall_back(here, error, published.number, listener));
            }
            if same_game.is_none() && release.is_game(&server.revision) {
                same_game = Some(release.clone());
            }
            known.push(release);
        }
        if let Some(here) = here {
            return Ok(here);
        }
        // The server can run the one this launcher cannot read, and no other lets the player in then.
        if needs_newer {
            return Err(Error::NeedsNewerProgram);
        }
        let release = match same_game {
            Some(release) => {
                self.install(checked, &release, listener)?;
                release
            }
            None => self.latest(checked, listener)?,
        };
        let lacking =
            server.sets.iter().filter(|set| !release.holds_set(set)).map(|set| set_name(&known, set)).collect();
        go_on(listener, Step::LacksSets(lacking))?;
        Ok(release)
    }

    /// Keep the latest release, the one before, the one last joined on the server and the one about to start.
    fn tidy(&self, checked: &Checked, starting: u32) -> Result<()> {
        let Some(game_lock) = Lock::try_take(&self.folder.game_lock())? else {
            return Ok(());
        };
        let latest = checked.listing.latest().map(|published| published.number);
        let installed = self.folder.installed().into_iter().map(|release| release.head.number);
        let mut numbers: Vec<u32> = latest.into_iter().chain(installed).collect();
        numbers.dedup();
        numbers.truncate(2);
        numbers.push(starting);
        let on_server = self.server().and_then(|address| self.joined().get(&address).copied());
        numbers.extend(on_server);
        self.folder.keep_only(|number| numbers.contains(&number), &game_lock);
        Ok(())
    }

    fn joined_path(&self) -> PathBuf {
        self.folder.root.join("joined.json")
    }

    /// The addresses this player has started a game on, with the release of the last time.
    fn joined(&self) -> BTreeMap<String, u32> {
        let json = fs::read(self.joined_path()).unwrap_or_default();
        serde_json::from_slice(&json).unwrap_or_default()
    }

    /// The game runs already, so a disk too full for this note is no reason to say it does not.
    fn remember_joined(&self, address: &str, release: u32) {
        let mut joined = self.joined();
        joined.insert(address.to_owned(), release);
        let _ = write_whole(&self.joined_path(), &serde_json::to_vec(&joined).expect("only strings and numbers"));
    }
}

fn go_on(listener: &mut Listener, step: Step) -> Result<()> {
    if listener(step) { Ok(()) } else { Err(Error::Stopped) }
}

/// The installed release, when the newer one that `error` is about cannot be had.
fn fall_back(installed: Option<Release>, error: Error, newer: u32, listener: &mut Listener) -> Result<Release> {
    let Some(installed) = installed.filter(|_| !matches!(error, Error::Stopped)) else {
        return Err(error);
    };
    // `check` told why the newer launcher is not here.
    if !matches!(error, Error::NeedsNewerProgram) {
        go_on(listener, Step::WithoutFeed { error: &error, release: Some(newer) })?;
    }
    Ok(installed)
}

fn runs(release: &Release, server: &ServerInfo) -> bool {
    release.is_game(&server.revision) && server.sets.iter().all(|set| release.holds_set(set))
}

/// A server names its sets by id alone, so the name comes from any release that has another version of it.
fn set_name(known: &[Release], wanted: &SetId) -> String {
    let same = known.iter().flat_map(|release| &release.sets).find(|set| set.id.grfid == wanted.grfid);
    same.map_or_else(|| format!("set {}", wanted.grfid), |set| format!("another version of {}", set.file))
}
