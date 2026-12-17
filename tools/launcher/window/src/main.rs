//! The launcher friends download: it keeps the game up to date and starts it.

#![windows_subsystem = "windows"]

mod app;
mod field;
mod jobs;
mod model;
mod notes;
mod paint;
mod scene;
#[cfg(test)]
mod states;
mod terminal;
mod text;

use std::path::PathBuf;
use std::process::ExitCode;

use launcher_core::data::Data;
use launcher_core::feed::Feed;
use launcher_core::install::Folder;
use launcher_core::launch::{Launcher, Target};
use launcher_core::query::{BadAddress, read_address, read_friend};
use launcher_core::update;

const USAGE: &str = "\
openttd-alive keeps the game up to date and starts it. It opens its window, with a button pressed for an option here.

  --join [ADDRESS | +CODE]   join the server, or a friend's game by address or invite code
  --code TEXT                leave this in the field for a friend's game
  --menu                     open the game
  --host                     open the game's window to host a world
  --update                   only update, with --no-window
  --no-window                say everything here instead, and stay until the game ends
  --name NAME                the name other players see
  --server ADDRESS           the server that --join alone joins, remembered
  --folder DIR               keep everything here instead of the usual place";

enum Action {
    Play(Target),
    Update,
}

struct Arguments {
    folder: PathBuf,
    name: Option<String>,
    server: Option<String>,
    code: Option<String>,
    action: Option<Action>,
    window: bool,
}

fn arguments() -> Result<Arguments, String> {
    let folder = Folder::default_root("openttd-alive");
    let mut parsed = Arguments { folder, name: None, server: None, code: None, action: None, window: true };
    let mut left = std::env::args().skip(1).peekable();
    while let Some(argument) = left.next() {
        match argument.as_str() {
            "--join" => {
                let target = match left.next_if(|next| !next.starts_with("--")) {
                    Some(text) => {
                        Target::Friend(read_friend(&text).ok_or(format!("{text} is not an address or a code"))?)
                    }
                    None => Target::Server,
                };
                parsed.action = Some(Action::Play(target));
            }
            "--code" => parsed.code = Some(left.next().ok_or("--code needs a text")?),
            "--menu" => parsed.action = Some(Action::Play(Target::Menu)),
            "--host" => parsed.action = Some(Action::Play(Target::Host)),
            "--update" => parsed.action = Some(Action::Update),
            "--no-window" => parsed.window = false,
            "--name" => parsed.name = Some(left.next().ok_or("--name needs a name")?),
            "--server" => {
                let address = left.next().ok_or("--server needs an address")?;
                parsed.server = read_address(&address).map_err(|problem| match problem {
                    BadAddress::InviteCode => format!("{address} is a friend's invite code"),
                    BadAddress::Other => format!("{address} is not an address"),
                })?;
            }
            "--folder" => parsed.folder = left.next().ok_or("--folder needs a path")?.into(),
            _ => return Err(format!("unknown option {argument}")),
        }
    }
    Ok(parsed)
}

fn main() -> ExitCode {
    update::answer_core_question();
    update::remove_old_program();
    let arguments = match arguments() {
        Ok(arguments) => arguments,
        Err(problem) => {
            eprintln!("{problem}\n\n{USAGE}");
            return ExitCode::FAILURE;
        }
    };
    let window = arguments.window;
    match run(arguments) {
        Ok(()) => ExitCode::SUCCESS,
        Err(problem) => {
            println!("{problem}");
            if window {
                show(&problem);
            }
            ExitCode::FAILURE
        }
    }
}

fn run(arguments: Arguments) -> Result<(), String> {
    let readable = |problem: launcher_core::Error| problem.to_string();
    let folder = Folder::open(arguments.folder).map_err(readable)?;
    if let Some(name) = arguments.name {
        Data::new(&folder).set_player_name(&name).map_err(readable)?;
    }
    let launcher = Launcher { feed: Feed::ours(folder.feed()), folder };
    if let Some(server) = arguments.server {
        launcher.set_server(Some(&server)).map_err(readable)?;
    }
    if !arguments.window {
        return terminal::run(&launcher, arguments.action.as_ref()).map_err(readable);
    }
    let wanted = match arguments.action {
        Some(Action::Play(target)) => Some(target),
        Some(Action::Update) | None => None,
    };
    app::run(launcher, wanted, arguments.code.as_deref())
}

/// Windows gives a program with a window no terminal to say why it cannot open one.
#[cfg(windows)]
fn show(problem: &str) {
    use std::ptr::null_mut;
    use windows_sys::Win32::UI::WindowsAndMessaging::{MB_ICONERROR, MessageBoxW};

    let wide = |text: &str| text.encode_utf16().chain([0]).collect::<Vec<u16>>();
    let (text, title) = (wide(problem), wide("OpenTTD Alive"));
    // SAFETY: both texts end in a zero and outlive the call.
    unsafe { MessageBoxW(null_mut(), text.as_ptr(), title.as_ptr(), MB_ICONERROR) };
}

#[cfg(not(windows))]
fn show(_problem: &str) {}
