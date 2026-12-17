//! Every button as an option, told line by line, for a PC without a screen and for the checks.

use std::time::Duration;

use launcher_core::launch::{Check, Launcher, Outcome, Started, Step, Waiting};
use launcher_core::{Error, Result, update};

use crate::{Action, USAGE};

pub fn run(launcher: &Launcher, action: Option<&Action>) -> Result<()> {
    let mut last = String::new();
    let mut listener = |step: Step| {
        if let Some(line) = describe(&step).filter(|line| *line != last) {
            println!("{line}");
            last = line;
        }
        true
    };
    let again = || update::restart(std::env::args_os().skip(1));

    match action {
        None => {
            println!("{USAGE}");
            Ok(())
        }
        Some(Action::Update) => match launcher.check(&mut listener)? {
            Check::NewLauncher => Err(again()),
            Check::UpToDate(checked) => {
                let release = launcher.latest(&checked, &mut listener)?;
                println!("release {} is installed", release.head.number);
                Ok(())
            }
        },
        Some(Action::Play(target)) => match launcher.play(target, &mut listener)? {
            Outcome::NewLauncher => Err(again()),
            Outcome::Started(started) => watch(launcher, *started),
        },
    }
}

/// Stay until the game ends, to say when the server moves on without it.
fn watch(launcher: &Launcher, mut started: Started) -> Result<()> {
    println!("release {} runs", started.release.head.number);
    let mut told = false;
    loop {
        if started.game.try_wait().is_ok_and(|ended| ended.is_some()) {
            return Ok(());
        }
        let moved = started.joined.as_ref().and_then(|joined| launcher.server_moved(joined, &started.release));
        if !told && moved.is_some() {
            println!("the server has moved to another release, join again");
            told = true;
        }
        std::thread::sleep(Duration::from_secs(5));
    }
}

fn describe(step: &Step) -> Option<String> {
    let line = match step {
        Step::WithoutFeed { error: error @ Error::DiskFull { .. }, .. } => format!("not updated, {error}"),
        Step::WithoutFeed { error, .. } => format!("no update now, {error}"),
        Step::Downloading(progress) => {
            let tenths = (progress.done * 10).checked_div(progress.total).unwrap_or_default();
            format!("downloading release {}, {}%", progress.release, tenths * 10)
        }
        Step::Waiting(Waiting::NotFound) => "nothing is found at that address, trying again".to_owned(),
        Step::Waiting(Waiting::Off) => "the server is off, waiting for it".to_owned(),
        Step::Waiting(Waiting::Starting) => "the server is starting, waiting for it".to_owned(),
        Step::Waiting(Waiting::PlayersFull) => "the server is full, waiting for a place".to_owned(),
        Step::Waiting(Waiting::CompaniesFull) => "the server has no company left, waiting for one".to_owned(),
        Step::LacksSets(sets) if sets.is_empty() => "no release is the game this server runs".to_owned(),
        Step::LacksSets(sets) => format!("no release has all sets of this server, missing {}", sets.join(", ")),
        Step::Listed(_) | Step::UpdatingLauncher(_) | Step::Starting(_) => return None,
    };
    Some(line)
}
