//! The game as a server without a window, read and typed to through pipes.

use std::io::{self, BufRead, BufReader, Write};
use std::os::unix::process::CommandExt;
use std::path::Path;
use std::process::{Child, ChildStdin, ExitStatus, Stdio};
use std::sync::mpsc::Sender;

use launcher_core::install::Folder;
use launcher_core::lock::Lock;
use launcher_core::{Error, Result};
use rustix::process::{Pid, Signal, kill_process, set_parent_process_death_signal};

use crate::Event;

pub struct Game {
    child: Child,
    console: ChildStdin,
}

impl Game {
    /// Start a release on a save, or on a new world. Linux tells it to quit when this thread ends, whatever ends it.
    pub fn start(
        folder: &Folder,
        number: u32,
        save: Option<&Path>,
        lock: &Lock,
        events: Sender<Event>,
    ) -> Result<Self> {
        let broken = |_: io::Error| Error::GameBroken;
        let (output, input) = io::pipe().map_err(broken)?;
        let mut command = folder.game_command(number);
        command.arg("-D");
        if let Some(save) = save {
            command.arg("-g").arg(save);
        }
        command.stdin(Stdio::piped()).stdout(input.try_clone().map_err(broken)?).stderr(input);
        // Its own group, so Ctrl+C reaches only this program, which then lets the game save.
        command.process_group(0);
        // SAFETY: prctl is safe between fork and exec.
        unsafe {
            command.pre_exec(|| Ok(set_parent_process_death_signal(Some(Signal::TERM))?));
        }

        lock.pass_to_children(true)?;
        let spawned = command.spawn();
        lock.pass_to_children(false)?;
        // The command holds the pipe's other end, which would keep the reader from seeing the game end.
        drop(command);
        let mut child = spawned.map_err(broken)?;
        let console = child.stdin.take().expect("piped above");

        std::thread::spawn(move || {
            for line in BufReader::new(output).split(b'\n').map_while(io::Result::ok) {
                let text = String::from_utf8_lossy(&line).trim_end().to_owned();
                if events.send(Event::Line(text)).is_err() {
                    return;
                }
            }
            let _ = events.send(Event::GameEnded);
        });
        Ok(Self { child, console })
    }

    /// Type a line in its console. A game that just died cannot hear it, and its end is heard next.
    pub fn type_line(&mut self, line: &str) {
        let _ = writeln!(self.console, "{line}").and_then(|()| self.console.flush());
    }

    pub fn ask_to_quit(&self) {
        let _ = kill_process(Pid::from_child(&self.child), Signal::TERM);
    }

    pub fn kill(&mut self) {
        let _ = self.child.kill();
    }

    /// How it ended, after its output did.
    pub fn status(mut self) -> Option<ExitStatus> {
        self.child.wait().ok()
    }
}
