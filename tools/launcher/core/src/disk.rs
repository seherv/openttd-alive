//! Files changed in one step, so a crash or a full disk leaves the old one or the new one.

use std::fs::{self, File};
use std::io::{self, Write};
use std::path::{Path, PathBuf};
use std::time::Duration;

use crate::error::{At, Result};

/// Give a file this content. One that has it already is left alone, so a full disk stops no start.
pub fn write_whole(path: &Path, content: &[u8]) -> Result<()> {
    if fs::read(path).is_ok_and(|old| old == content) {
        return Ok(());
    }
    in_one_step(path, |part| File::create(part)?.write_all(content))
}

/// Copy the content alone. With its rights too, a read-only save would make a copy that cannot be synced.
pub fn copy_whole(from: &Path, to: &Path) -> Result<()> {
    let mut source = File::open(from).at(from)?;
    in_one_step(to, |part| io::copy(&mut source, &mut File::create(part)?).map(drop))
}

fn in_one_step(path: &Path, fill: impl FnOnce(&Path) -> io::Result<()>) -> Result<()> {
    let part = with_suffix(path, "part");
    let done = fill(&part).and_then(|()| sync(&part)).and_then(|()| rename(&part, path));
    if done.is_err() {
        let _ = fs::remove_file(&part);
    }
    done.at(path)
}

/// Windows flushes only what is open for writing.
pub fn sync(path: &Path) -> io::Result<()> {
    File::options().write(true).open(path)?.sync_all()
}

/// Rename, with a few more tries on Windows, where a virus scanner holds a new file open for a moment.
pub fn rename(from: &Path, to: &Path) -> io::Result<()> {
    const ACCESS_DENIED: i32 = 5;
    const SHARING_VIOLATION: i32 = 32;

    for _ in 0..20 {
        match fs::rename(from, to) {
            Err(error) if cfg!(windows) && matches!(error.raw_os_error(), Some(ACCESS_DENIED | SHARING_VIOLATION)) => {
                std::thread::sleep(Duration::from_millis(250));
            }
            done => return done,
        }
    }
    fs::rename(from, to)
}

/// `world.sav` and `part` make `world.sav.part`.
pub fn with_suffix(path: &Path, suffix: &str) -> PathBuf {
    let mut name = path.as_os_str().to_owned();
    name.push(".");
    name.push(suffix);
    name.into()
}
