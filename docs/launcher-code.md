# Launcher code

How `tools/launcher/` is split and tested. The rules it follows are the cases and joins of
[design/launcher.md](design/launcher.md), and the window's states are in
[ui/launcher-window.md](ui/launcher-window.md).

## Parts

- `core/`: the Rust library both programs use. `launch.rs` holds what a button does, `feed.rs` talks to GitHub,
  `release.rs` is `release.json` both ways, `install.rs` the folders of installed releases, `data.rs` and `ini.rs` the
  player's settings, `query.rs` asks a server what it runs, `lock.rs` tells whether a game is open, `update.rs`
  replaces the program itself, `disk.rs` writes and renames files so a kill or a full disk leaves the old one.
- `core/src/bin/release_pack.rs`: turns a staged folder into packs and `release.json`. The release takes
  the core version the packer was built with, so it and the programs come from one build.
- `server/`: `openttd-alive-server`. `host.rs` decides which release runs which save, `settings.rs` is `server.cfg`.
- `window/`: the launcher. `--help` lists its options, and `--no-window` does a button's work in a terminal.
- `window/assets/icon/`: the launcher's icon, one PNG a size. 16 and 20 are drawn by hand, since a shrunk one smears.
  `window/build.rs` makes the `.ico` from them and puts it in the `.exe`.
- `stage.py`: lays out a release, one folder per pack. It refuses a game built with uncommitted changes.
  `crate_licences.py` gives it the licences of the Rust libraries in the programs.
- `defaults.cfg`: the settings a new player starts with, only those that differ from the game's own. Write a value the
  way the game writes it back, or it looks like the player's change.

## Window

- `model.rs` is everything the window knows. A press or news from a job goes in, a list of effects comes out, and it
  starts and draws nothing itself, so a test reaches any state without a screen or a network.
- `scene.rs` turns the model into one list of items with their places. Drawing, clicks and Tab all read that list.
- `paint.rs` draws the list, `text.rs` and `field.rs` are its text and its typing fields, `notes.rs` the release notes
  and the credits.
- `app.rs` owns the real window and carries out the effects. `jobs.rs` runs them on threads: one updates, one does the
  pressed button, two look at the server and at the game, and one names the release a server runs, since GitHub can
  take long to answer. `terminal.rs` is the same work with no window.
- A press that was cancelled can still send news. Each job has a number, and the model drops news of any other.

## Make a release

- `tools/release/release.py NOTES` makes one, by [design/launcher-releases.md](design/launcher-releases.md). Without
  `--try` it replaces what the public repo shows, so run that only when the user asks for it.
- `--try FOLDER` does all of it on this PC with `jgrpp/build`. FOLDER stands in for GitHub and keeps the releases, so a
  second run is an update of the first. It needs both repos committed and takes 6 minutes.
- Without `--try`, GitHub builds what changed (35 minutes when the game did), and its Windows installs and plays the
  draft (25 minutes). `--draft` stops there, and nobody else sees the release.
- It searches for the server's address too, which it reads from this PC's launcher (`server.txt`). With no launcher set
  up here it says so and goes on.
- `tools/release/release_test.py` runs every case with small stand-ins in 10 seconds. Run it after a change there.
- `tools/release/public_check.py` searches what is committed for keys, private links and personal details, in 10
  seconds. A harmless hit goes in its `ACCEPTED`.

## Files in the launcher's folder

- `releases/<n>/`, `data/` and `feed/`: the installed releases, the player's own files, the last answers from GitHub.
- `server.txt`: the address the friend pasted. `game.log`: what the last game printed, for a game that does not start.
- `install.lock`, `program.lock`, `game.lock`: held while a release installs, while the launcher replaces itself, and
  while a game is open. Two launchers can be open, and the second waits its turn for `install.lock` and `program.lock`.

## Build and test

- `cargo test`, `cargo clippy --all-targets` in `tools/launcher/`. No test leaves 127.0.0.1.
- `cargo test` also draws every state of the mockup sheet to `tools/launcher/target/launcher-states/NN.png`. Compare
  them with the sheet after a change to the look.
- `tools/launcher/launcher_check.py [--build FOLDER] [--keep] [CASE ...]` runs the cases with the real game, 4
  minutes and about 700 MB in `/tmp` for all 57. `--keep` leaves the logs, the saves and the screens.
- The W cases click and type in the real window on an Xvfb screen of their own (`screen.py`). They need `Xvfb`,
  `xdotool` and ImageMagick's `import`.
- `--windows-cases` runs the 21 cases that also run on Windows, against `stand_in_server.py`, since the server program
  needs Linux. `--release FOLDER` takes the game and the sets from a packed release.
- On GitHub's Windows `tools/release/windows_check.py` runs them, with `windows_screen.py` in place of `screen.py`.
  `system.py` holds what differs between the systems. Its logs and pictures are the run's `windows-check` artifact.
- `tools/launcher/host_check.py` checks which company a returning player gets. `PEEPS_BINARY` picks the game.
- Never delete `target/check-core1` or `target/check-core2` while the check runs, since it builds there.
- `OPENTTD_ALIVE_FEED` points a program at another feed. `OPENTTD_ALIVE_TEST_MINUTE` is how many seconds a minute
  lasts in the server program.
- A test server is `local` on 127.0.0.1. No test asks the real Game Coordinator for an invite code.
