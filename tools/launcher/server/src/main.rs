//! Keep the game running as a server with no window, always on the newest release that can run its world.

mod game;
mod host;
mod settings;
mod state;

use std::io::{BufRead, Write};
use std::path::PathBuf;
use std::process::ExitCode;
use std::sync::Arc;
use std::sync::mpsc::{Receiver, RecvTimeoutError, Sender, channel};
use std::time::Duration;

use launcher_core::feed::Feed;
use launcher_core::install::Folder;
use launcher_core::release::{ProgramKind, Release, ReleaseHead};
use launcher_core::{Error, Result, update};
use signal_hook::consts::{SIGHUP, SIGINT, SIGTERM};
use signal_hook::iterator::Signals;

use crate::host::{End, Host};

const USAGE: &str = "\
openttd-alive-server hosts a world for friends and keeps its game up to date.

  --save FILE    start from this save, used only while the server has no world yet
  --folder DIR   keep everything here instead of ~/.local/share/openttd-alive-server

Its settings are in server.cfg in that folder, written on the first start. A line typed here goes to the game's
console, and quit saves the world and stops the server.";

pub enum Event {
    Line(String),
    GameEnded,
    Typed(String),
    StopAsked,
    Looked(Looked),
}

/// What a look at the feed brought, or what went wrong.
pub type Looked = std::result::Result<Found, String>;

pub enum Found {
    /// Installed and ready to start.
    Release(Box<Release>),
    /// This release needs the server program that now lies in place of this one.
    NewProgram(ReleaseHead),
}

impl Found {
    pub fn number(&self) -> u32 {
        match self {
            Self::Release(release) => release.head.number,
            Self::NewProgram(head) => head.number,
        }
    }
}

struct Arguments {
    folder: PathBuf,
    save: Option<PathBuf>,
}

/// A minute, which the check makes shorter.
pub fn minutes(count: u32) -> Duration {
    let test = std::env::var("OPENTTD_ALIVE_TEST_MINUTE").ok().and_then(|seconds| seconds.parse().ok());
    Duration::from_secs_f32(test.unwrap_or(60.0)) * count
}

pub fn say(text: &str) {
    show(&format!("server: {text}"));
}

/// Print a line. The terminal may be gone, which must not keep the world from being saved.
pub fn show(line: &str) {
    let _ = writeln!(std::io::stdout(), "{line}");
}

fn arguments() -> std::result::Result<Arguments, String> {
    let mut parsed = Arguments { folder: Folder::default_root("openttd-alive-server"), save: None };
    let mut left = std::env::args_os().skip(1);
    while let Some(argument) = left.next() {
        let mut path = || left.next().map(PathBuf::from).ok_or_else(|| format!("{} needs a path", argument.display()));
        match argument.to_str() {
            Some("--save") => parsed.save = Some(path()?),
            Some("--folder") => parsed.folder = path()?,
            Some("--help" | "-h") => return Err(String::new()),
            _ => return Err(format!("unknown option {}", argument.display())),
        }
    }
    Ok(parsed)
}

fn main() -> ExitCode {
    update::answer_core_question();
    let arguments = match arguments() {
        Ok(arguments) => arguments,
        Err(problem) if problem.is_empty() => {
            println!("{USAGE}");
            return ExitCode::SUCCESS;
        }
        Err(problem) => {
            eprintln!("{problem}\n\n{USAGE}");
            return ExitCode::FAILURE;
        }
    };
    match run(arguments) {
        Ok(()) => ExitCode::SUCCESS,
        Err(problem) => {
            say(&problem);
            ExitCode::FAILURE
        }
    }
}

fn run(arguments: Arguments) -> std::result::Result<(), String> {
    let text = |error: Error| error.to_string();
    let folder = Folder::open(arguments.folder).map_err(text)?;
    let feed = Arc::new(Feed::ours(folder.feed()));
    let (sender, events) = channel();
    listen(&sender).map_err(|error| error.to_string())?;

    let (looks, asked) = channel();
    let Some(mut host) = Host::new(folder.clone(), Arc::clone(&feed), looks, sender.clone(), events)? else {
        return Ok(());
    };
    if let Some(save) = arguments.save {
        host.take_first_save(&save)?;
    }
    std::thread::spawn(move || keep_looking(&feed, &folder, &asked, &sender));

    match host.run()? {
        End::Stopped => Ok(()),
        End::NewProgram => Err(update::restart(std::env::args_os().skip(1)).to_string()),
    }
}

/// Hear the owner: what they type, and the signals that ask a program to stop.
fn listen(sender: &Sender<Event>) -> std::io::Result<()> {
    let typed = sender.clone();
    std::thread::spawn(move || {
        for line in std::io::stdin().lock().lines().map_while(std::io::Result::ok) {
            let is_quit = ["quit", "exit"].contains(&line.trim());
            if typed.send(if is_quit { Event::StopAsked } else { Event::Typed(line) }).is_err() {
                return;
            }
        }
    });
    let mut signals = Signals::new([SIGTERM, SIGINT])?;
    if !outlives_terminal() {
        signals.add_signal(SIGHUP)?;
    }
    let stops = sender.clone();
    std::thread::spawn(move || {
        for _ in signals.forever() {
            if stops.send(Event::StopAsked).is_err() {
                return;
            }
        }
    });
    Ok(())
}

/// Whether `nohup` started this program, which tells it to ignore the end of its terminal.
fn outlives_terminal() -> bool {
    let status = std::fs::read_to_string("/proc/self/status").unwrap_or_default();
    let ignored = status.lines().find_map(|line| line.strip_prefix("SigIgn:"));
    let mask = ignored.and_then(|mask| u64::from_str_radix(mask.trim(), 16).ok());
    mask.is_some_and(|mask| mask >> (SIGHUP - 1) & 1 == 1)
}

/// Look at the feed when the host asks, which names the releases to skip, and every 15 minutes. A download runs beside
/// the game.
fn keep_looking(feed: &Feed, folder: &Folder, asked: &Receiver<Vec<u32>>, sender: &Sender<Event>) {
    let mut skipped = Vec::new();
    loop {
        match asked.recv_timeout(minutes(15)) {
            Ok(skipped_now) => skipped = skipped_now,
            Err(RecvTimeoutError::Timeout) => {}
            Err(RecvTimeoutError::Disconnected) => return,
        }
        let looked = newest(feed, folder, &skipped).map_err(|problem| problem.to_string());
        if sender.send(Event::Looked(looked)).is_err() {
            return;
        }
    }
}

/// Install the newest release that has not failed here, after putting a newer server program in place if it needs one.
fn newest(feed: &Feed, folder: &Folder, skipped: &[u32]) -> Result<Found> {
    let listing = feed.list()?;
    let wanted = listing.releases.iter().find(|published| !skipped.contains(&published.number));
    let published = wanted.ok_or(Error::NothingInstalled)?;
    let head = feed.head(published)?;
    if folder.update_program(feed, &listing, &head, ProgramKind::Server, &mut |_| true)? {
        return Ok(Found::NewProgram(head));
    }
    let release = feed.release(published)?;
    if !folder.has(head.number) {
        say(&format!("downloading release {}", head.number));
        folder.install(feed, &listing, &release, &mut |_| true)?;
    }
    Ok(Found::Release(Box::new(release)))
}
