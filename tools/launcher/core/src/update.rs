//! Replace the running launcher or server program with a newer one.

use std::ffi::OsString;
use std::io;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::time::{Duration, Instant};
use std::{env, fs};

use crate::disk::{rename, sync};
use crate::error::{At, Error, Result};
use crate::feed::{Feed, Listing};
use crate::install::{Folder, Progress};
use crate::lock::Lock;
use crate::release::{CORE_VERSION, Os, ProgramKind, ReleaseHead, sha256_of};

/// Asks a program which version it is, to see that it runs here before it replaces a working one.
const CORE_QUESTION: &str = "--core";
/// Long, since a virus scanner can read the whole file first.
const ANSWER_TIME: Duration = Duration::from_secs(30);

impl Folder {
    /// Put the release's own program in place of this one, when it is newer. Start it with `restart`.
    ///
    /// Args:
    ///     progress: Hears of each step, and returns false to stop.
    pub fn update_program(
        &self,
        feed: &Feed,
        listing: &Listing,
        head: &ReleaseHead,
        kind: ProgramKind,
        progress: &mut dyn FnMut(Progress) -> bool,
    ) -> Result<bool> {
        if head.core <= CORE_VERSION {
            return Ok(false);
        }
        let for_here = head.programs.iter().find(|program| program.kind == kind && program.os == Os::HERE);
        let program = for_here.ok_or(Error::UpdateFailed)?;

        let mut tell = |done| progress(Progress { release: head.number, done, total: program.size });
        let _updating = Lock::wait(&self.root.join("program.lock"), &mut || tell(0))?;
        let here = this_program()?;
        let is_the_new_one = |path: &Path| sha256_of(path).is_ok_and(|hash| hash == program.sha256);
        // The server looks again before it gets to restart, and the launcher's two jobs can both get here.
        if is_the_new_one(&here) {
            // A release packed with the wrong program names this very one, and a restart would change nothing.
            return if answers(&here, head.core) { Ok(true) } else { Err(Error::UpdateFailed) };
        }
        let new = beside(&here, "new");
        // One that did not run stays, so it is not downloaded again at every look.
        if !is_the_new_one(&new) {
            let name = format!("{}/{}", head.number, program.asset);
            feed.download(listing, &name, &program.sha256, &new, &mut tell)?;
            sync(&new).at(&new)?;
        }
        fs::set_permissions(&new, here.metadata().at(&here)?.permissions()).at(&new)?;
        if !answers(&new, head.core) {
            return Err(Error::UpdateFailed);
        }
        replace(&here, &new)?;
        Ok(true)
    }
}

/// End a program that was only asked its version. The first thing both programs do.
pub fn answer_core_question() {
    if env::args_os().nth(1).is_some_and(|argument| argument == CORE_QUESTION) {
        println!("{CORE_VERSION}");
        std::process::exit(0);
    }
}

fn answers(program: &Path, core: u32) -> bool {
    let mut command = Command::new(program);
    command.arg(CORE_QUESTION).stdin(Stdio::null()).stdout(Stdio::piped()).stderr(Stdio::null());
    let Ok(mut asked) = command.spawn() else { return false };
    let until = Instant::now() + ANSWER_TIME;
    while asked.try_wait().is_ok_and(|ended| ended.is_none()) {
        if Instant::now() > until {
            let _ = asked.kill();
        }
        std::thread::sleep(Duration::from_millis(20));
    }
    let said = asked.wait_with_output().map(|output| output.stdout).unwrap_or_default();
    String::from_utf8_lossy(&said).trim() == core.to_string()
}

/// Windows keeps a running program's file from being written or deleted, but not from being renamed.
fn replace(here: &Path, new: &Path) -> Result<()> {
    if !cfg!(windows) {
        return rename(new, here).at(here);
    }
    let old = beside(here, "old");
    rename(here, &old).at(here)?;
    let replaced: io::Result<()> = rename(new, here);
    if replaced.is_err() {
        rename(&old, here).at(here)?;
    }
    replaced.at(here)
}

fn this_program() -> Result<PathBuf> {
    let path = env::current_exe().at(Path::new("this program"))?;
    // Linux names a replaced file so, which a second update in one run meets.
    let clean = path.to_string_lossy().trim_end_matches(" (deleted)").to_owned();
    Ok(clean.into())
}

/// `openttd-alive-new.exe` beside `openttd-alive.exe`, since Windows runs no other kind of name.
fn beside(here: &Path, word: &str) -> PathBuf {
    let name = here.file_stem().unwrap_or_default().to_string_lossy().into_owned();
    here.with_file_name(format!("{name}-{word}{}", env::consts::EXE_SUFFIX))
}

/// Delete what an update on Windows had to leave.
pub fn remove_old_program() {
    if cfg!(windows)
        && let Ok(here) = this_program()
    {
        let _ = fs::remove_file(beside(&here, "old"));
    }
}

/// Start the new program and end this one.
pub fn restart(arguments: impl IntoIterator<Item = OsString>) -> Error {
    let Ok(here) = this_program() else { return Error::UpdateFailed };
    let mut command = Command::new(here);
    command.args(arguments);

    #[cfg(unix)]
    {
        use std::os::unix::process::CommandExt;
        let _ = command.exec();
        Error::UpdateFailed
    }
    #[cfg(not(unix))]
    match command.spawn() {
        Ok(_) => std::process::exit(0),
        Err(_) => Error::UpdateFailed,
    }
}

#[cfg(test)]
mod tests {
    use serde_json::json;

    use super::*;

    #[test]
    fn a_release_that_names_this_very_program_as_newer_asks_for_no_restart() {
        let root = env::temp_dir().join(format!("launcher-update-{}", std::process::id()));
        let folder = Folder::open(root.clone()).unwrap();
        let os = if cfg!(windows) { "windows" } else { "linux" };
        let hash = sha256_of(&env::current_exe().unwrap()).unwrap();
        let program = json!({"kind": "launcher", "os": os, "asset": "launcher", "sha256": hash, "size": 1});
        let head = json!({"number": 5, "core": CORE_VERSION + 1, "programs": [program]});
        let head: ReleaseHead = serde_json::from_value(head).unwrap();
        let feed = Feed::new("http://127.0.0.1:1".to_owned(), folder.feed());

        let done = folder.update_program(&feed, &Listing::default(), &head, ProgramKind::Launcher, &mut |_| true);
        fs::remove_dir_all(root).unwrap();
        assert!(matches!(done, Err(Error::UpdateFailed)), "{done:?}");
    }
}
