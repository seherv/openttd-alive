//! Start an installed release on the player's folder.

use std::ffi::OsString;
use std::fs::File;
use std::path::PathBuf;
use std::process::{Child, Command, Stdio};
use std::time::Duration;

use crate::data::Data;
use crate::error::{Error, Result};
use crate::install::Folder;
use crate::lock::Lock;
use crate::release::Release;

/// A game that cannot start ends within this time. One the player quits that fast ended well.
const START_TIME: Duration = Duration::from_secs(5);
/// A look at whether a game is open holds its lock for a moment itself, so one look is not enough to call it open.
const LOCK_TRIES: u32 = 3;

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Opening {
    Menu,
    /// The game's own window to start a server.
    HostWindow,
    /// Straight into a server, by address or by `+` and its invite code.
    Server(String),
}

impl Opening {
    fn arguments(&self) -> Vec<OsString> {
        match self {
            Self::Menu => Vec::new(),
            Self::HostWindow => vec!["-H".into()],
            Self::Server(address) => vec!["-n".into(), address.into()],
        }
    }
}

impl Folder {
    pub fn game_open(&self) -> Result<bool> {
        Ok(self.take_game_lock()?.is_none())
    }

    fn take_game_lock(&self) -> Result<Option<Lock>> {
        let mut tries = 0;
        let mut again = || {
            tries += 1;
            tries < LOCK_TRIES
        };
        match Lock::wait(&self.game_lock(), &mut again) {
            Ok(lock) => Ok(Some(lock)),
            Err(Error::Stopped) => Ok(None),
            Err(error) => Err(error),
        }
    }

    /// What the game said since its last start.
    pub fn game_log(&self) -> PathBuf {
        self.root.join("game.log")
    }

    pub fn game_command(&self, number: u32) -> Command {
        let program = if cfg!(windows) { "openttd.exe" } else { "openttd" };
        let mut command = Command::new(self.release(number).join(program));
        let config: PathBuf = Data::new(self).config();
        // -X leaves out the folders of any other OpenTTD on this PC.
        command.arg("-c").arg(config).arg("-X").current_dir(self.data());
        command
    }

    /// Bring the settings up to the release and start it. The game holds the lock from then on.
    pub fn start(&self, release: &Release, opening: &Opening) -> Result<Child> {
        let lock = self.take_game_lock()?.ok_or(Error::GameOpen)?;
        Data::new(self).prepare(release)?;
        let mut command = self.game_command(release.head.number);
        command.args(opening.arguments());
        // Without a log on a full disk the game still plays.
        if let Ok(log) = File::create(self.game_log())
            && let Ok(errors) = log.try_clone()
        {
            command.stdin(Stdio::null()).stdout(log).stderr(errors);
        }
        lock.pass_to_children(true)?;
        let mut game = command.spawn().map_err(|_| Error::GameBroken)?;
        lock.pass_to_children(false)?;
        drop(lock);

        std::thread::sleep(START_TIME);
        match game.try_wait() {
            Ok(Some(status)) if !status.success() => Err(Error::GameBroken),
            _ => Ok(game),
        }
    }
}

/// Ask a game to quit, as its close button does. One with a world open asks the player first.
pub fn ask_to_quit(game: &Child) {
    platform::ask_to_quit(game.id());
}

#[cfg(unix)]
mod platform {
    pub fn ask_to_quit(process: u32) {
        let process = i32::try_from(process).ok().and_then(rustix::process::Pid::from_raw);
        if let Some(process) = process {
            let _ = rustix::process::kill_process(process, rustix::process::Signal::TERM);
        }
    }
}

#[cfg(windows)]
mod platform {
    use windows_sys::Win32::Foundation::{HWND, LPARAM};
    use windows_sys::Win32::UI::WindowsAndMessaging::{EnumWindows, GetWindowThreadProcessId, PostMessageW, WM_CLOSE};
    use windows_sys::core::BOOL;

    pub fn ask_to_quit(process: u32) {
        // SAFETY: the callback only runs during this call.
        unsafe { EnumWindows(Some(close_if_of), process as LPARAM) };
    }

    unsafe extern "system" fn close_if_of(window: HWND, process: LPARAM) -> BOOL {
        let mut owner = 0;
        // SAFETY: the window comes from the system, and `owner` outlives the call.
        unsafe {
            GetWindowThreadProcessId(window, &mut owner);
            if owner as LPARAM == process {
                PostMessageW(window, WM_CLOSE, 0, 0);
            }
        }
        1
    }
}
