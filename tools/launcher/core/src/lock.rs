//! Locks that free themselves when the last program that holds them ends, however it ends.

use std::fs::File;
use std::path::Path;

use crate::error::{Error, Result};

/// An open file that keeps others out. The game gets a copy at its start, so the lock lasts as long as the game.
pub struct Lock {
    file: File,
}

impl Lock {
    /// Take the lock, or None when another program holds it.
    pub fn try_take(path: &Path) -> Result<Option<Self>> {
        platform::try_open(path).map(|file| file.map(|file| Self { file }))
    }

    /// Take the lock once whoever holds it is done, unless `go_on` says to stop.
    pub fn wait(path: &Path, go_on: &mut dyn FnMut() -> bool) -> Result<Self> {
        loop {
            if let Some(lock) = Self::try_take(path)? {
                return Ok(lock);
            }
            if !go_on() {
                return Err(Error::Stopped);
            }
            std::thread::sleep(std::time::Duration::from_millis(200));
        }
    }

    pub fn pass_to_children(&self, pass: bool) -> Result<()> {
        platform::set_inherit(&self.file, pass)
            .map_err(|source| Error::File { path: "the lock file".into(), source: source.into() })
    }
}

#[cfg(unix)]
mod platform {
    use std::fs::{File, TryLockError};
    use std::io;
    use std::os::fd::AsFd;

    use super::*;
    use crate::error::At;

    pub fn try_open(path: &Path) -> Result<Option<File>> {
        let file = File::options().create(true).truncate(false).write(true).open(path).at(path)?;
        match file.try_lock() {
            Ok(()) => Ok(Some(file)),
            Err(TryLockError::WouldBlock) => Ok(None),
            Err(TryLockError::Error(source)) => Err(Error::File { path: path.to_owned(), source: source.into() }),
        }
    }

    pub fn set_inherit(file: &File, inherit: bool) -> io::Result<()> {
        use rustix::io::{FdFlags, fcntl_setfd};
        Ok(fcntl_setfd(file.as_fd(), if inherit { FdFlags::empty() } else { FdFlags::CLOEXEC })?)
    }
}

/// A lock on a region belongs to one process on Windows, so there the file is opened for one user at a time, which a
/// copy of the handle keeps up.
#[cfg(windows)]
mod platform {
    use std::fs::File;
    use std::io;
    use std::os::windows::fs::OpenOptionsExt;
    use std::os::windows::io::AsRawHandle;

    use windows_sys::Win32::Foundation::{ERROR_SHARING_VIOLATION, HANDLE_FLAG_INHERIT, SetHandleInformation};

    use super::*;

    pub fn try_open(path: &Path) -> Result<Option<File>> {
        match File::options().create(true).truncate(false).write(true).share_mode(0).open(path) {
            Ok(file) => Ok(Some(file)),
            Err(error) if error.raw_os_error() == Some(ERROR_SHARING_VIOLATION as i32) => Ok(None),
            Err(source) => Err(Error::File { path: path.to_owned(), source: source.into() }),
        }
    }

    pub fn set_inherit(file: &File, inherit: bool) -> io::Result<()> {
        let flags = if inherit { HANDLE_FLAG_INHERIT } else { 0 };
        // SAFETY: the handle is open for as long as `file` is borrowed.
        let done = unsafe { SetHandleInformation(file.as_raw_handle(), HANDLE_FLAG_INHERIT, flags) };
        if done == 0 { Err(io::Error::last_os_error()) } else { Ok(()) }
    }
}
