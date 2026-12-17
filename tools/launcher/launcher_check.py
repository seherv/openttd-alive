"""Run every launcher and server case of docs/design/launcher.md on this PC, with the real game and a fake GitHub.

  python3 tools/launcher/launcher_check.py [--build FOLDER | --release FOLDER] [--windows-cases] [--keep] [CASE ...]

Each case has its own folders, feed and port, so several run at once. Not here: J10, J11 and H2, which
host_check.py covers. tools/release/release_check.py plays a packed release with the pieces here. On Windows only the
cases with something of Windows in them run, against a stand-in for the server program. --windows-cases is that here.
"""

import argparse
import contextlib
import functools
import json
import os
import random
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import time
import traceback
from collections.abc import Callable, Iterator, Mapping, Sequence
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass, field
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_github import FakeGitHub
from host_check import CLIENT_LINE
from stage import revision_of, stage_packed, stage_release
from system import GAME, OS, SUFFIX, WINDOWS, compile_program, descendants, games_of, is_running, kill

if WINDOWS:
    from windows_screen import Screen
else:
    from screen import Screen

ROOT = Path(__file__).resolve().parents[2]
LAUNCHER = ROOT / "tools/launcher"
STAND_IN = LAUNCHER / "stand_in_server.py"
# GitHub's Windows PC has 4 cores, and some days it runs at half its speed.
AT_ONCE = 4 if WINDOWS else 6
PATIENCE = 240 if WINDOWS else 90
# Headless, quiet and small, as a player can set it by hand. The plain land generator takes half a second on any seed,
# where the mod's own can put a city of 24,000 on this map and take a minute.
PLAIN_LAND = "land_generator = 0\n"
TEST_CONFIG = f"""[misc]
videodriver = "null:until_exit"
sounddriver = "null"
musicdriver = "null"
[game_creation]
map_x = 7
map_y = 7
{PLAIN_LAND}"""
# A game with a window, for the cases that close it as a player would.
WINDOW_CONFIG = TEST_CONFIG.replace("null:until_exit", "win32" if WINDOWS else "sdl")
SERVER_CONFIG = "[server]\nname = check\nport = {port}\nvisibility = local\npause_when_empty = {pause}\n"
# In place of a game, where only its start matters.
NOTING_GAME = """fn main() {
    let game = std::env::current_exe().unwrap();
    let arguments: Vec<String> = std::env::args().skip(1).collect();
    std::fs::write(game.ancestors().nth(3).unwrap().join("started.txt"), arguments.join(" ")).unwrap();
    std::thread::sleep(std::time::Duration::from_secs(600));
}
"""
BROKEN_PROGRAM = "fn main() { std::process::exit(1) }"
CRASHING_GAME = "#!/bin/sh\necho 'World running, players can join'\nsleep 1\nexit 139\n"
REFUSING_GAME = "#!/bin/sh\necho 'Loading requested map failed; closing server.'\nexit 0\n"
# A world runs until its console says quit, and one save kills it.
PICKY_GAME = """#!/bin/sh
case "$*" in *deadly*) exit 139 ;; esac
echo 'World running, players can join'
while read -r line; do [ "$line" = quit ] && exit 0; done
"""

TRAINS = "set-peeps_trains/newgrf/peeps_trains.grf"
TITLE = "OpenTTD Alive"
# What the launcher calls its folder where programs keep a user's files.
FOLDER_NAME = "openttd-alive"
# Places in the launcher's window, each beside the text, where a button has its plain colour.
JOIN, OPEN = (45, 111), (45, 191)
# The end of the button in the bar, whatever it says.
ACT = (506, 523)
SERVER = (557, 523)
NOWHERE = (860, 200)


class Failed(Exception):
    """What a case expected and did not see."""


def expect(passed: bool, what: str) -> None:
    if not passed:
        raise Failed(what)


def until(condition: Callable[[], bool], what: str, seconds: float = PATIENCE) -> None:
    end = time.monotonic() + seconds
    while not condition():
        expect(time.monotonic() < end, what)
        time.sleep(0.1)


@dataclass
class Programs:
    """The launcher and server program of each core version, and the packed releases.

    Args:
        installer: The launcher that the stand-in for the server program installs with. None hosts with the real one.
    """

    work: Path
    releases: dict[str, dict[str, Path]] = field(default_factory=dict)
    installer: Path | None = None

    def built(self, name: str, core: int) -> Path:
        return LAUNCHER / f"target/check-core{core}/release/{name}{SUFFIX}"

    def program(self, kind: str, core: int = 1) -> Path:
        return self.built(f"openttd-alive-{kind}", core)

    def build(self) -> None:
        # The server program does not build on Windows.
        wanted = ["--package", "launcher-core", "--package", "openttd-alive-launcher"] if WINDOWS else []
        for core in (1, 2):
            environment = {**os.environ, "OPENTTD_ALIVE_CORE_VERSION": str(core)}
            command = ["cargo", "build", "--release", "--locked", "--quiet", "--target-dir", f"target/check-core{core}", *wanted]
            subprocess.run(command, cwd=LAUNCHER, env=environment, check=True, timeout=1200)

    def brought(self, core: int) -> dict[str, Path]:
        """What a release of this core version brings for this system."""
        return {kind: self.program(kind, core) for kind in (("launcher",) if WINDOWS else ("launcher", "server"))}

    def pack(self, name: str, stage: Path, number: int, revision: str, core: int = 1, programs: Mapping[str, Path] | None = None) -> None:
        """Pack a release. `programs` are the launcher and server program it brings."""
        out = self.work / f"release-{name}"
        out.mkdir()
        extra = [f"{kind}:{OS}:{path}" for kind, path in (programs or {}).items()]
        # A release is of the core its packer was built with.
        command = [self.built("release_pack", core), stage, out, str(number), revision, "1", *extra]
        subprocess.run(command, check=True, timeout=300, stdout=subprocess.DEVNULL)
        self.releases[name] = {path.name: path for path in out.iterdir()}


def change_game(stage: Path, commit: str, other_commit: str) -> None:
    """Make the game of a stage one of another commit."""
    game = stage / f"game-{OS}/{GAME}"
    content = game.read_bytes()
    expect(commit.encode() in content, f"{commit} in the game")
    game.write_bytes(content.replace(commit.encode(), other_commit.encode()))


def change_trains(stage: Path) -> None:
    """Make the train set of a stage another version, which is told by its checksum."""
    trains = stage / TRAINS
    content = trains.read_bytes()
    changed = content.replace(b"openttd-alive trains", b"openttd alive trains")
    expect(changed != content, "the name in the train set")
    trains.unlink()
    trains.write_bytes(changed)


def pack_releases(work: Path, lay_out: Callable[[Path], str], windows_cases: bool) -> Programs:
    """Pack the releases of every case.

    Args:
        lay_out: Puts the game and the sets in a folder for the packer, and returns the game's revision.
        windows_cases: Whether only those that run on Windows too are wanted.
    """
    programs = Programs(work)
    programs.build()
    if windows_cases:
        programs.installer = programs.program("launcher")

    first, second, third = (work / f"stage-{name}" for name in ("first", "second", "third"))
    revision = lay_out(first)
    commit = revision.rpartition("-g")[2]
    next_commit = "0123456789"
    next_revision = revision.replace(commit, next_commit)
    shutil.copytree(first, third, symlinks=True)
    change_game(third, commit, next_commit)
    shutil.copytree(third, second, symlinks=True)
    change_trains(second)

    programs.pack("first", first, 1, revision, programs=programs.brought(1))
    programs.pack("second", second, 2, next_revision)
    programs.pack("new programs", second, 2, next_revision, core=2, programs=programs.brought(2))
    broken = compile_program(BROKEN_PROGRAM, work / f"broken_program{SUFFIX}")
    programs.pack("broken programs", second, 2, next_revision, core=2, programs=dict.fromkeys(programs.brought(2), broken))
    noting = compile_program(NOTING_GAME, work / f"noting_game{SUFFIX}")
    stand_ins = {"noting": (1, noting.read_bytes())}
    if not windows_cases:
        # Another set, with the second release's game.
        programs.pack("set only", third, 3, next_revision)
        stand_ins |= {
            "crashing": (3, CRASHING_GAME.encode()),
            "refusing": (3, REFUSING_GAME.encode()),
            "deadly save": (3, PICKY_GAME.encode()),
            "fixed": (4, PICKY_GAME.encode()),
        }
    for name, (number, game) in stand_ins.items():
        stage = work / f"stage-{name}"
        shutil.copytree(second, stage, symlinks=True)
        (stage / f"game-{OS}/{GAME}").write_bytes(game)
        programs.pack(name, stage, number, next_revision)
    if not windows_cases:
        # Nothing but another default setting, which no server asks for.
        settings = second / "settings/defaults.cfg"
        changed = settings.read_bytes() + b"\n[misc]\ncheck_of_release_3 = true\n"
        settings.unlink()
        settings.write_bytes(changed)
        programs.pack("settings only", second, 3, next_revision)
    for stage in work.glob("stage-*"):
        shutil.rmtree(stage)
    return programs


def free_port() -> int:
    """A port below the ones Linux hands to outgoing connections, so nothing takes it before the server does."""
    while True:
        port = random.randrange(10000, 32000)
        with socket.socket() as probe, contextlib.suppress(OSError):
            probe.bind(("127.0.0.1", port))
            return port


@dataclass
class Running:
    """A launcher or server program this check started."""

    process: subprocess.Popen[str]
    log: Path
    since: float
    """When it was about to start."""
    read: int = 0

    def text(self) -> str:
        """What it printed since the last line waited for."""
        return self.log.read_text(errors="replace")[self.read :]

    def saw(self, text: str, seconds: float = PATIENCE) -> str:
        """Wait for a text and read past it, so the next wait is for something newer."""
        until(lambda: text in self.text(), f'"{text}" in {self.log}', seconds)
        before, _, after = self.text().partition(text)
        self.read += len(before) + len(text)
        return after

    def type(self, line: str) -> None:
        assert self.process.stdin is not None
        self.process.stdin.write(line + "\n")
        self.process.stdin.flush()

    def games(self) -> list[int]:
        return games_of(self.process.pid, self.since)

    def game(self) -> int:
        until(lambda: len(self.games()) == 1, f"one game under {self.log}")
        return self.games()[0]

    def ended(self, seconds: float = PATIENCE) -> int:
        return self.process.wait(timeout=seconds)


@dataclass
class Case:
    """One case's folder, feed and port."""

    folder: Path
    programs: Programs
    github: FakeGitHub = field(default_factory=FakeGitHub)
    port: int = field(default_factory=free_port)
    running: list[Running] = field(default_factory=list)
    screens: list[Screen] = field(default_factory=list)

    def publish(self, name: str) -> None:
        files = self.programs.releases[name]
        number = json.loads(files["release.json"].read_text())["number"]
        self.github.publish(f"r{number}", files, notes=f"notes of {name}")

    def run(
        self, command: Sequence[str | Path], name: str, minute: float = 60, cwd: Path | None = None,
        variables: Mapping[str, str] | None = None,
    ) -> Running:
        feed = {"OPENTTD_ALIVE_FEED": self.github.url, "OPENTTD_ALIVE_TEST_MINUTE": str(minute)}
        environment = {**(variables or os.environ), **feed}
        log = self.folder / f"{name}-{len(self.running)}.log"
        since = time.time()
        with log.open("w") as output:
            process = subprocess.Popen(
                command, stdin=subprocess.PIPE, stdout=output, stderr=subprocess.STDOUT, text=True, env=environment, cwd=cwd
            )
        running = Running(process, log, since)
        self.running.append(running)
        return running

    def player(self, name: str) -> Path:
        """A launcher's folder whose game has no window."""
        folder = self.folder / name
        (folder / "data").mkdir(parents=True, exist_ok=True)
        config = folder / "data/openttd.cfg"
        if not config.exists():
            config.write_text(TEST_CONFIG)
        return folder

    def launcher(
        self, name: str, *arguments: str, named: bool = True, knows_server: bool = False, program: Path | None = None
    ) -> Running:
        """Start the launcher without its window. `knows_server` leaves the address to an earlier run."""
        base: list[str | Path] = [program or self.programs.program("launcher"), "--no-window", "--folder", self.player(name)]
        if named:
            base += ["--name", name]
        if not knows_server:
            base += ["--server", f"127.0.0.1:{self.port}"]
        return self.run([*base, *arguments], name)

    def window(self, name: str, *arguments: str, program: Path | None = None, config: str = TEST_CONFIG) -> tuple[Running, Screen]:
        """Open the launcher's window on a screen of its own."""
        screen = Screen()
        self.screens.append(screen)
        folder = self.player(name)
        (folder / "data/openttd.cfg").write_text(config)
        running = self.run([program or self.programs.program("launcher"), "--folder", folder, *arguments], name, variables=screen.environment)
        screen.wait_for(TITLE)
        return running, screen

    def server(
        self,
        *arguments: str | Path,
        minute: float = 60,
        pause: str = "yes",
        program: Path | None = None,
        config: str = "",
        name: str = "host",
        before: Sequence[str | Path] = (),
    ) -> Running:
        """Start the server program, or its stand-in. `before` is a command that starts it in turn, such as nohup."""
        folder = self.player(name)
        host: list[str | Path] = [program or self.programs.program("server")]
        if self.programs.installer is not None:
            host = [sys.executable, STAND_IN, "--launcher", self.programs.installer]
        if config:
            (folder / "data/openttd.cfg").write_text(TEST_CONFIG + config)
        (folder / "server.cfg").write_text(SERVER_CONFIG.format(port=self.port, pause=pause))
        return self.run([*before, *host, "--folder", folder, *arguments], name, minute=minute)

    def stop(self) -> None:
        for number, screen in enumerate(self.screens):
            # What it started must be stopped without the picture too.
            with contextlib.suppress(OSError, subprocess.SubprocessError):
                screen.save(self.folder / f"screen-{number}.png")
        for running in self.running:
            started = list(descendants(running.process.pid, running.since)) if WINDOWS else []
            if running.process.poll() is None:
                started += running.games()
                running.process.kill()
                running.process.wait(timeout=30)
            for process in started:
                # It can have ended by itself meanwhile.
                with contextlib.suppress(OSError):
                    kill(process)
        for screen in self.screens:
            screen.stop()
        self.github.stop()


def company(server: Running, name: str, seconds: float = PATIENCE) -> int:
    """The company a player is in by the server's own list, once they are in one."""
    found: list[int] = []

    def listed() -> bool:
        server.type("clients")
        time.sleep(0.5)
        found.extend(int(number) for _, who, number in CLIENT_LINE.findall(server.text()) if who == name and int(number) < 16)
        return bool(found)

    until(listed, f"{name} in a company", seconds)
    server.read += len(server.text())
    return found[-1]


def close_game(running: Running) -> None:
    """End the player's game as a crash would, which needs no window to click. Sooner, the launcher calls it broken."""
    until(lambda: " runs\n" in running.log.read_text(), f"the game up in {running.log}")
    kill(running.game())
    running.ended()


CASES: dict[str, tuple[str, Callable[[Case], None]]] = {}
WINDOWS_CASES: set[str] = set()


def case(names: str, label: str, windows: bool = False) -> Callable[[Callable[[Case], None]], Callable[[Case], None]]:
    """Add a case under its numbers on the design page. `windows` runs it there too."""

    def add(run: Callable[[Case], None]) -> Callable[[Case], None]:
        CASES[names] = (label, run)
        if windows:
            WINDOWS_CASES.add(names)
        return run

    return add


def hosted(
    test: Case, release: str = "first", minute: float = 60, pause: str = "yes", program: Path | None = None, config: str = ""
) -> Running:
    """A server up on a release."""
    test.publish(release)
    server = test.server(minute=minute, pause=pause, program=program, config=config)
    server.saw("is up on port")
    return server


def stop(server: Running) -> None:
    if WINDOWS:
        server.type("quit")
    else:
        server.process.send_signal(signal.SIGTERM)
    expect(server.ended() == 0, "a clean stop")


def crash(server: Running, times: int) -> None:
    for _ in range(times - 1):
        os.kill(server.game(), signal.SIGSEGV)
        server.saw("the game crashed and starts again")
        server.saw("is up on port")
    os.kill(server.game(), signal.SIGSEGV)


@case("J1 J2 J9", "joins with a new company, comes back to it, and gets a new one when it is gone", windows=True)
def joins(test: Case) -> None:
    server = hosted(test, config="[network]\nmax_companies = 2\n")
    first = test.launcher("ana", "--join")
    expect(company(server, "ana") == 1, "ana in company 1")
    close_game(first)
    other = test.launcher("ben", "--join")
    expect(company(server, "ben") == 2, "ben in company 2")
    close_game(other)
    again = test.launcher("ana", "--join")
    expect(company(server, "ana") == 1, "ana back in company 1, with the list full")
    close_game(again)
    late = test.launcher("cleo", "--join")
    late.saw("no company left")
    server.type("reset_company 1")
    late.saw("release 1 runs")
    expect(company(server, "cleo") == 1, "cleo in the free company")
    server.type("reset_company 2")
    back = test.launcher("ben", "--join")
    expect(company(server, "ben") == 2, "ben in a new company after theirs went")
    close_game(back)
    close_game(late)


@case("J3", "installs the server's release when it is older or newer than its own", windows=True)
def other_release(test: Case) -> None:
    server = hosted(test)
    test.publish("second")
    updated = test.launcher("ana", "--update")
    updated.saw("release 2 is installed")
    older = test.launcher("ana", "--join")
    older.saw("release 1 runs")
    company(server, "ana")
    close_game(older)
    stop(server)

    newer_server = test.server()
    newer_server.saw("release 2 is up")
    newer = test.launcher("ana", "--join")
    newer.saw("release 2 runs")
    company(newer_server, "ana")


@case("J3b", "tells two releases of one game apart by the server's sets")
def set_only(test: Case) -> None:
    server = hosted(test, "second")
    test.publish("set only")
    joined = test.launcher("ana", "--join")
    joined.saw("release 2 runs")
    company(server, "ana")


@case("J3c", "joins with the newest release the server takes, or with its own when that cannot be downloaded")
def newest_that_runs(test: Case) -> None:
    server = hosted(test, "second")
    test.launcher("ana", "--update").saw("release 2 is installed")
    test.publish("settings only")
    new_packs = set(test.programs.releases["settings only"]) - set(test.programs.releases["second"])
    test.github.damaged = {name: 99 for name in new_packs if name.endswith(".pack")}
    expect(len(test.github.damaged) == 1, f"one new pack, got {new_packs}")
    without = test.launcher("ana", "--join")
    without.saw("no update now, ")
    without.saw("release 2 runs")
    company(server, "ana")
    close_game(without)

    test.github.damaged = {}
    updated = test.launcher("ana", "--join")
    updated.saw("release 3 runs")
    company(server, "ana")


@case("J4", "joins without GitHub, or says the server moved on", windows=True)
def offline(test: Case) -> None:
    server = hosted(test)
    test.launcher("ana", "--update").saw("release 1 is installed")
    test.github.stop()
    joined = test.launcher("ana", "--join", knows_server=True)
    joined.saw("no update now, cannot reach GitHub")
    joined.saw("release 1 runs")
    company(server, "ana")
    close_game(joined)
    stop(server)

    test.github.start(test.github.port)
    test.publish("second")
    newer = test.server()
    newer.saw("release 2 is up")
    test.github.stop()
    test.launcher("ana", "--join").saw("not installed here and cannot be downloaded now")
    test.github.start(test.github.port)


@case("J4b", "remembers the server given once, and takes no invite code for it", windows=True)
def server_once(test: Case) -> None:
    server = hosted(test)
    test.launcher("ana", "--join", knows_server=True).saw("no server to join yet")
    test.launcher("ana", "--server", "+AbC123", knows_server=True).saw("+AbC123 is a friend's invite code")
    test.launcher("ana", "--update").saw("release 1 is installed")
    joined = test.launcher("ana", "--join", knows_server=True)
    joined.saw("release 1 runs")
    company(server, "ana")


@case("J5", "says the server is off, starting or full, and joins once it can")
def waits(test: Case) -> None:
    test.publish("first")
    with socket.socket() as silent:
        silent.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        silent.bind(("127.0.0.1", test.port))
        silent.listen()
        test.launcher("starting", "--join").saw("the server is starting")
    for running in test.running:
        running.process.kill()
    first = test.launcher("ana", "--join")
    first.saw("the server is off")
    server = test.server(config="[network]\nmax_clients = 2\n")
    first.saw("release 1 runs")
    company(server, "ana")
    second = test.launcher("ben", "--join")
    second.saw("release 1 runs")
    company(server, "ben")
    third = test.launcher("cleo", "--join")
    third.saw("the server is full")
    close_game(second)
    third.saw("release 1 runs")
    company(server, "cleo")


@case("J5b", "takes the release the server came back with, when that came out during the wait")
def waits_for_newer(test: Case) -> None:
    test.publish("first")
    test.launcher("ana", "--update").saw("release 1 is installed")
    waiting = test.launcher("ana", "--join")
    waiting.saw("the server is off")
    test.publish("second")
    server = test.server()
    server.saw("release 2 is up")
    waiting.saw("release 2 runs")
    company(server, "ana")


@case("J6 P1 H1", "passes the game an address, a code, or the window to host, and asks for a name first", windows=True)
def openings(test: Case) -> None:
    test.publish("noting")
    test.launcher("ana", "--menu", named=False).saw("no player name yet")
    started = test.player("ana") / "started.txt"
    for arguments, wanted in {("--menu",): "-X", ("--host",): "-X -H", ("--join", "+AbC123"): "-X -n +AbC123"}.items():
        running = test.launcher("ana", *arguments)
        running.saw("release 1 runs")
        expect(started.read_text().strip().endswith(wanted), f"{wanted} after the folder, got {started.read_text()}")
        close_game(running)
    private = (test.player("ana") / "data/private.cfg").read_text()
    expect('client_name = "ana"' in private, "the name in private.cfg")


@case("J6b", "joins a friend's game by address")
def friend(test: Case) -> None:
    server = hosted(test)
    joined = test.launcher("ana", "--join", f"127.0.0.1:{test.port}")
    joined.saw("release 1 runs")
    company(server, "ana")


@case("J7", "names the sets of a server that no release has")
def unknown_sets(test: Case) -> None:
    server = hosted(test, "set only")
    test.github.releases = [release for release in test.github.releases if release.tag != "r3"]
    test.publish("second")
    joined = test.launcher("ana", "--join")
    joined.saw("no release has all sets of this server, missing another version of peeps_trains.grf")
    joined.saw("release 2 runs")
    # The launcher asks the server every 5 seconds, and this one did not move.
    time.sleep(12)
    expect("has moved" not in joined.text(), "nothing about a move")
    expect(server.process.poll() is None, "the server still up")


@case("J8", "says when the server moves to a new release while the player's game is open")
def moved(test: Case) -> None:
    server = hosted(test, minute=2)
    joined = test.launcher("ana", "--join")
    joined.saw("release 1 runs")
    company(server, "ana")
    test.publish("second")
    server.saw("release 2 is ready")
    server.saw("A new version is out")
    server.saw("release 2 is up")
    joined.saw("the server has moved to another release")


@case("P2 P3 P5", "keeps saves, options and settings through an update, in the game's own files", windows=True)
def own_files(test: Case) -> None:
    test.publish("first")
    data = test.player("ana") / "data"
    played = test.launcher("ana", "--menu")
    played.saw("release 1 runs")
    time.sleep(3)
    close_game(played)
    applied = settings_of(test.player("ana") / "applied.cfg")

    # The game writes its files only when it quits by itself, and no window is there to close.
    quitting = subprocess.run(
        [test.player("ana") / f"releases/1/{GAME}", "-c", data / "openttd.cfg", "-X", "-v", "null:ticks=20"],
        cwd=data, capture_output=True, text=True, timeout=PATIENCE,
    )
    expect(quitting.returncode == 0, f"the game quits, said {quitting.stderr[-300:]}")
    written = settings_of(data / "openttd.cfg")
    changed = {key: (value, written.get(key)) for key, value in applied.items() if key[0] != "newgrf" and written.get(key) != value}
    changed = {key: both for key, both in changed.items() if key[1] not in ("map_x", "map_y")}
    expect(not changed, f"defaults.cfg as the game writes it, but {changed}")

    sets = [(key, value) for (section, key), value in written.items() if section == "newgrf"]
    expect(len(sets) == 8, f"8 sets, got {sets}")
    lines = (data / "openttd.cfg").read_text().replace("station_spread = 15", "station_spread = 20")
    lines = lines.replace("itl_houses.grf = 0 0 0", "itl_houses.grf = 1 0 0")
    (data / "openttd.cfg").write_text(lines)
    (data / "save").mkdir(exist_ok=True)
    (data / "save/mine.sav").write_text("a world")

    test.publish("second")
    played = test.launcher("ana", "--menu")
    played.saw("release 2 runs")
    after = settings_of(data / "openttd.cfg")
    expect(after["station", "station_spread"] == "20", "the changed setting kept")
    houses = [value for (section, key), value in after.items() if section == "newgrf" and "itl_houses" in key]
    expect(houses == ["1 0 0"], f"the changed options kept, got {houses}")
    expect((data / "save/mine.sav").read_text() == "a world", "the save kept")


def settings_of(path: Path) -> dict[tuple[str, str], str]:
    section = ""
    values = {}
    for line in path.read_text(errors="replace").splitlines():
        if line.startswith("["):
            section = line.strip("[] ")
        elif "=" in line and line[0] not in "#;":
            key, _, value = line.partition("=")
            values[section, key.strip()] = value.strip()
    return values


@case("S1 S3 S10 S11", "makes a world, goes on with it after a restart, takes console lines, and pauses while empty")
def first_world(test: Case) -> None:
    test.publish("first")
    # Short days, or a still clock and a running one look the same for minutes.
    server = test.server(config="[economy]\nday_length_factor = 1\n")
    server.saw("starting release 1 on a new world")
    server.saw("release 1 is up on port")
    server.type("save by_hand")
    server.saw("Map successfully saved to 'by_hand.sav'")
    pause = settings_of(test.player("host") / "data/openttd.cfg")["network", "min_active_clients"]
    expect(pause == "1", "the world set to pause with nobody on")
    first_date = date_of(server)
    time.sleep(4)
    expect(date_of(server) == first_date, "the clock still while nobody is on")
    server.process.send_signal(signal.SIGTERM)
    expect(server.ended() == 0, "a clean stop")

    again = test.server(pause="no")
    again.saw("exit.sav")
    again.saw("is up on port")
    first_date = date_of(again)
    time.sleep(4)
    expect(date_of(again) != first_date, "the clock runs on with pause_when_empty = no")
    again.type("quit")
    expect(again.ended() == 0, "the program ends when the owner types quit")


def date_of(server: Running) -> str:
    server.type("getdate")
    return server.saw("Date: ").splitlines()[0]


@case("S2", "starts from a given save once, and not again")
def given_save(test: Case) -> None:
    server = hosted(test)
    server.type("save world")
    server.saw("Map successfully saved to")
    server.type("quit")
    server.ended()
    given = test.folder / "given.sav"
    shutil.move(test.player("host") / "data/save/world.sav", given)
    shutil.rmtree(test.player("host"))

    server = test.server("--save", given)
    server.saw("data/save/given.sav")
    server.saw("is up on port")
    server.type("quit")
    server.ended()
    server = test.server("--save", given)
    server.saw("is not used, the server goes on with")
    server.saw("exit.sav")
    server.saw("is up on port")


@case("S2b", "takes a save named in capitals, and no half copied or missing one")
def odd_saves(test: Case) -> None:
    test.publish("first")
    saves = test.player("host") / "data/save"
    saves.mkdir()
    for name, problem in {"gone.sav": "gone.sav", "notes.txt": "is no save"}.items():
        if name == "notes.txt":
            (test.folder / name).write_text("notes")
        refused = test.server("--save", test.folder / name)
        refused.saw(problem)
        expect(refused.ended() == 1, "an error code")
    (saves / "given.SAV.part").write_text("half a world")
    server = test.server()
    server.saw("on a new world")
    server.saw("is up on port")
    server.type("save given")
    server.saw("Map successfully saved to")
    stop(server)

    given = test.folder / "given.SAV"
    shutil.move(saves / "given.sav", given)
    given.chmod(0o444)
    shutil.rmtree(test.player("host"))
    cut_off = test.folder / "cut_off.sav"
    cut_off.write_bytes(given.read_bytes()[:2000])
    refused = test.server("--save", cut_off)
    refused.saw("no save loads, so the server stops")
    refused.ended()
    server = test.server("--save", given)
    server.saw("data/save/given.SAV")
    server.saw("is up on port")


@case("S12", "goes back one save when the newest does not load, and renames it once the older one runs")
def bad_save(test: Case) -> None:
    server = hosted(test)
    server.type("save good")
    server.saw("Map successfully saved to")
    server.type("quit")
    server.ended()
    saves = test.player("host") / "data/save"
    (saves / "autosave/exit.sav").unlink(missing_ok=True)
    (saves / "bad.sav").write_bytes((saves / "good.sav").read_bytes()[:2000])
    server = test.server()
    server.saw("bad.sav does not load")
    server.saw("good.sav")
    server.saw("bad.sav is now")
    server.saw("is up on port")
    expect((saves / "bad.sav.broken").exists() and not (saves / "bad.sav").exists(), "bad.sav renamed")


@case("S13", "stops when no save loads, and renames none")
def no_save(test: Case) -> None:
    test.publish("first")
    saves = test.player("host") / "data/save"
    saves.mkdir()
    for name in ("one.sav", "two.sav"):
        (saves / name).write_text("not a world")
    server = test.server()
    server.saw("no save loads, so the server stops")
    expect(server.ended() == 1, "an error code")
    expect(sorted(path.name for path in saves.glob("*.sav*")) == ["one.sav", "two.sav"], "both saves as they were")


@case("S13b", "starts no new world when the only saves are those set aside")
def only_set_aside(test: Case) -> None:
    test.publish("first")
    saves = test.player("host") / "data/save"
    saves.mkdir()
    half_saved = saves / "autosave0.sav.tmp-1a2b3c4d"
    half_saved.write_text("half a world")
    server = test.server()
    server.saw("release 1 is up")
    stop(server)

    for save in saves.rglob("*.sav"):
        save.rename(f"{save}.broken")
    server = test.server()
    server.saw("no save is left but those set aside")
    expect(server.ended() == 1, "an error code")


@case("S14", "stops when another program has its port")
def port_taken(test: Case) -> None:
    test.publish("first")
    for family, address in {socket.AF_INET: "127.0.0.1", socket.AF_INET6: "::1"}.items():
        with socket.socket(family) as other:
            other.bind((address, test.port))
            other.listen()
            server = test.server()
            server.saw("is taken by another program")
            expect(server.ended() == 1, "an error code")


@case("S4 S7", "moves to a new release by itself, also after GitHub was out of reach")
def changeover(test: Case) -> None:
    # The new release counts as good only once its world has played, and nobody is on here.
    server = hosted(test, minute=0.5, pause="no")
    test.github.stop()
    server.saw("no update now, cannot reach GitHub")
    test.github.start(test.github.port)
    test.publish("second")
    server.saw("release 2 is ready")
    server.saw("Map successfully saved to 'update-2.sav'")
    server.saw("starting release 2 on")
    server.saw("release 2 is up")
    until(lambda: '"good":2' in (test.player("host") / "state.json").read_text(), "release 2 called good")
    server.process.send_signal(signal.SIGINT)
    expect(server.ended() == 0, "a clean stop")


@case("S4b", "stops at once when asked to during the change to a new release, and changes at the next start")
def stop_in_changeover(test: Case) -> None:
    server = hosted(test, minute=2)
    joined = test.launcher("ana", "--join")
    joined.saw("release 1 runs")
    company(server, "ana")
    test.publish("second")
    server.saw("A new version is out")
    server.type("quit")
    expect(server.ended() == 0, "a clean stop in the minute before the change")
    expect("starting" not in server.text(), "nothing started after the stop")
    close_game(joined)

    test.github.releases = [release for release in test.github.releases if release.tag != "r2"]
    shutil.rmtree(test.player("host") / "releases/2")
    server = test.server(minute=2)
    server.saw("exit.sav")
    server.saw("release 1 is up")
    test.publish("second")
    server.saw("Map successfully saved to 'update-2.sav'")
    stop(server)
    expect("starting" not in server.text(), "nothing started after the stop")
    server = test.server()
    server.saw("release 2 is up")


@case("S7b", "starts on the installed release when GitHub does not answer")
def silent_feed(test: Case) -> None:
    stop(hosted(test))
    test.github.silent = True
    server = test.server()
    server.saw("release 1 is up", seconds=20)
    server.saw("no update now")
    test.launcher("ana", "--update").saw("no release is installed yet")
    test.github.silent = False


@case("S6b", "starts again at once after a crash while a new release still downloads")
def crash_in_download(test: Case) -> None:
    server = hosted(test, minute=1)
    test.github.slow = True
    test.publish("second")
    server.saw("downloading release 2")
    os.kill(server.game(), signal.SIGSEGV)
    server.saw("the game crashed and starts again")
    server.saw("release 1 is up", seconds=20)
    test.github.slow = False
    server.saw("release 2 is up")


@case("S6c", "runs on when its state cannot be written, and goes back to the old release on a full disk")
def rollback_on_full_disk(test: Case) -> None:
    stop(hosted(test))
    disk = test.folder / "disk"
    disk.mkdir()
    server = test.server("--folder", disk, minute=1, before=small_disk(disk, test.player("host"), 900_000_000))
    server.saw("release 1 is up")
    test.publish("crashing")
    server.saw("starting release 3 on")
    fill_disk(server, disk)
    server.saw("back to release 1")
    server.saw("release 1 is up")
    fill_disk(server, disk)
    os.kill(server.game(), signal.SIGSEGV)
    server.saw("release 1 is up")


@case("S6d", "repairs a release that lost its settings file before it needs it")
def lost_settings(test: Case) -> None:
    stop(hosted(test))
    (test.player("host") / "releases/1/defaults.cfg").unlink()
    server = test.server()
    server.saw("are replaced")
    server.saw("release 1 is up")


@case("S12b", "goes back one save before a new release takes over, and blames no release for a bad save")
def bad_save_and_update(test: Case) -> None:
    server = hosted(test)
    server.type("save good")
    server.saw("Map successfully saved to")
    stop(server)
    saves = test.player("host") / "data/save"
    (saves / "autosave/exit.sav").unlink(missing_ok=True)
    (saves / "bad.sav").write_bytes((saves / "good.sav").read_bytes()[:2000])
    test.publish("second")
    server = test.server()
    server.saw("bad.sav is now")
    server.saw("release 1 is up")
    server.saw("release 2 is up")
    expect('"skipped":[]' in (test.player("host") / "state.json").read_text(), "no release skipped")


@case("S12c", "goes back one save when the newest kills the game that loads it")
def deadly_save(test: Case) -> None:
    test.publish("deadly save")
    saves = test.player("host") / "data/save"
    saves.mkdir()
    for age, name in enumerate(("deadly.sav", "good.sav")):
        (saves / name).write_text("a world")
        os.utime(saves / name, (time.time() - age, time.time() - age))
    server = test.server()
    server.saw("deadly.sav does not load")
    server.saw("deadly.sav is now")
    server.saw("release 3 is up")


@case("S5d", "takes a newer release when the only one here cannot run the world any more")
def fixed_release(test: Case) -> None:
    test.publish("refusing")
    saves = test.player("host") / "data/save"
    saves.mkdir()
    (saves / "world.sav").write_text("a world")
    test.server().saw("no save loads, so the server stops")
    test.publish("fixed")
    server = test.server()
    server.saw("so a newer one is looked for")
    server.saw("release 4 is up")


@case("S5", "goes back to the old release when the new one crashes 3 times")
def bad_release(test: Case) -> None:
    server = hosted(test, minute=1)
    test.publish("crashing")
    server.saw("release 3 is ready")
    server.saw("the game crashed 3 times in a row in release 3, back to release 1")
    server.saw("starting release 1 on")
    server.saw("update-3.sav")
    server.saw("release 1 is up")
    server.process.send_signal(signal.SIGTERM)
    server.ended()
    again = test.server()
    again.saw("release 1 is up")


@case("S5c", "goes back when the new release crashes after standing still for long, also in a moved folder")
def late_crash(test: Case) -> None:
    server = hosted(test, minute=0.5)
    test.publish("second")
    server.saw("release 2 is up")
    time.sleep(10)
    expect('"good":1' in (test.player("host") / "state.json").read_text(), "a still world calls no release good")
    stop(server)
    test.player("host").rename(test.folder / "moved")
    server = test.server(name="moved")
    server.saw("release 2 is up")
    crash(server, 3)
    server.saw("back to release 1")
    server.saw("update-2.sav")
    server.saw("release 1 is up")


@case("S5b", "goes back to the old release when the new one does not load the world")
def refusing_release(test: Case) -> None:
    server = hosted(test, minute=1)
    test.publish("refusing")
    server.saw("no save loads in release 3, back to release 1")
    server.saw("update-3.sav")
    server.saw("release 1 is up")
    broken = list((test.player("host") / "data/save").rglob("*.broken"))
    expect(not broken, f"no save called broken, got {broken}")


@case("S6", "starts the same world again after a crash, and stops after 3")
def crashes(test: Case) -> None:
    server = hosted(test)
    server.type("save world")
    server.saw("Map successfully saved to")
    for _ in range(2):
        os.kill(server.game(), signal.SIGSEGV)
        server.saw("the game crashed and starts again")
        server.saw("world.sav")
        server.saw("is up on port")
    os.kill(server.game(), signal.SIGSEGV)
    server.saw("the game crashed 3 times in a row, so the server stops")
    expect(server.ended() == 1, "an error code")


@case("S8", "replaces itself when a release needs a newer server program")
def new_server_program(test: Case) -> None:
    own = test.folder / "openttd-alive-server"
    shutil.copy(test.programs.program("server"), own)
    server = hosted(test, minute=0.5, pause="no", program=own)
    # Their closed connection is on the port for another minute.
    test.launcher("ana", "--join").saw("release 1 runs")
    company(server, "ana")
    test.publish("new programs")
    server.saw("Map successfully saved to 'update-2.sav'")
    server.saw("release 2 is up", seconds=120)
    expect(own.read_bytes() == test.programs.program("server", 2).read_bytes(), "the new program in its place")
    until(lambda: '"good":2' in (test.player("host") / "state.json").read_text(), "release 2 called good")
    server.process.send_signal(signal.SIGTERM)
    expect(server.ended() == 0, "a clean stop")


@case("S9", "keeps the old game when the world cannot be saved")
def save_fails(test: Case) -> None:
    server = hosted(test, minute=1)
    saves = test.player("host") / "data/save"
    saves.chmod(0o555)
    test.publish("second")
    server.saw("the world could not be saved, so release 2 waits")
    expect(len(server.games()) == 1, "the old game still running")
    saves.chmod(0o755)
    server.saw("release 2 is up")


@case("S9b", "plays on when the disk is full, and says that the world was not saved at the end")
def server_disk_full(test: Case) -> None:
    server = hosted(test, pause="no")
    stop(server)
    disk = test.folder / "disk"
    disk.mkdir()
    server = test.server("--folder", disk, before=small_disk(disk, test.player("host"), 60_000_000))
    server.saw("is up on port")
    fill_disk(server, disk)
    server.type("save by_hand")
    server.saw("failed")
    server.type("quit")
    server.saw("the game did not save the world as it quit")
    expect(server.ended() == 0, "a clean stop")


@case("S16", "runs on after its terminal closes under nohup, and saves and stops without it")
def terminal_closed(test: Case) -> None:
    server = hosted(test)
    server.process.send_signal(signal.SIGHUP)
    expect(server.ended() == 0, "a clean stop")
    server = test.server(before=["nohup"])
    server.saw("is up on port")
    server.process.send_signal(signal.SIGHUP)
    time.sleep(3)
    expect(len(server.games()) == 1, "the game still running")
    stop(server)


@case("S15", "saves the world when the server program itself is killed")
def killed_program(test: Case) -> None:
    server = hosted(test)
    game = server.game()
    server.process.kill()
    server.ended()
    until(lambda: not is_running(game), "the game gone")
    expect((test.player("host") / "data/save/autosave/exit.sav").exists(), "the world saved")
    again = test.server()
    again.saw("exit.sav")
    again.saw("is up on port")


@case("U1", "replaces itself and goes on with what was asked", windows=True)
def new_launcher(test: Case) -> None:
    own = test.folder / f"openttd-alive-launcher{SUFFIX}"
    shutil.copy(test.programs.program("launcher"), own)
    server = hosted(test)
    test.publish("new programs")
    joined = test.launcher("ana", "--join", program=own)
    joined.saw("release 1 runs")
    company(server, "ana")
    expect(own.read_bytes() == test.programs.program("launcher", 2).read_bytes(), "the new launcher in its place")


@case("S8b", "stays as it is when the newer server program does not run here")
def broken_server(test: Case) -> None:
    own = test.folder / "openttd-alive-server"
    shutil.copy(test.programs.program("server"), own)
    server = hosted(test, minute=0.5, program=own)
    test.publish("broken programs")
    server.saw("no update now, ")
    server.saw("does not run here")
    expect(len(server.games()) == 1, "the game still running")
    expect(own.read_bytes() == test.programs.program("server").read_bytes(), "the old server program in place")


@case("U1b", "stays as it is when the newer launcher does not run here", windows=True)
def broken_launcher(test: Case) -> None:
    own = test.folder / f"openttd-alive-launcher{SUFFIX}"
    shutil.copy(test.programs.program("launcher"), own)
    server = hosted(test)
    test.publish("broken programs")
    joined = test.launcher("ana", "--join", program=own)
    joined.saw("does not run here")
    joined.saw("release 1 runs")
    company(server, "ana")
    expect(own.read_bytes() == test.programs.program("launcher").read_bytes(), "the old launcher in place")


@case("U2b", "plays the old release when the new one's description is damaged", windows=True)
def bad_description(test: Case) -> None:
    test.publish("first")
    test.launcher("ana", "--update").saw("release 1 is installed")
    damaged = test.folder / "release.json"
    damaged.write_text('{"number": 2, "core": "one"}')
    test.github.publish("r2", {"release.json": damaged})
    played = test.launcher("ana", "--menu")
    played.saw("release 2 did not download whole")
    played.saw("release 1 runs")


@case("U2", "downloads a cut off or damaged pack again, and plays the old release when it stays bad", windows=True)
def bad_downloads(test: Case) -> None:
    test.publish("first")
    packs = [name for name in test.programs.releases["first"] if name.endswith(".pack")]
    test.github.cut = {packs[0]: 1}
    test.github.damaged = {packs[1]: 2}
    test.launcher("ana", "--update").saw("release 1 is installed")
    sent_first = len(test.github.sent)
    new_packs = set(test.programs.releases["second"]) - set(packs)
    test.github.damaged = {name: 99 for name in new_packs if name.endswith(".pack")}
    test.publish("second")
    played = test.launcher("ana", "--menu")
    played.saw("did not download whole")
    played.saw("release 1 runs")
    close_game(played)
    test.github.damaged = {}
    played = test.launcher("ana", "--menu")
    played.saw("release 2 runs")
    again = [name for name in test.github.sent[sent_first:] if name in packs]
    expect(not again, f"no unchanged pack sent again, got {again}")


@case("U3", "updates while a game is open, and starts no second one", windows=True)
def game_open(test: Case) -> None:
    test.publish("first")
    playing = test.launcher("ana", "--menu")
    playing.saw("release 1 runs")
    test.publish("second")
    test.launcher("ana", "--update").saw("release 2 is installed")
    test.launcher("ana", "--menu").saw("a game is open")


@case("U3b", "knows the game is open after the launcher that started it closed", windows=True)
def launcher_gone(test: Case) -> None:
    test.publish("first")
    playing = test.launcher("ana", "--menu")
    playing.saw("release 1 runs")
    game = playing.game()
    playing.process.kill()
    playing.ended()
    try:
        test.launcher("ana", "--menu").saw("a game is open")
    finally:
        kill(game)
    until(lambda: not is_running(game), "the game gone")
    test.launcher("ana", "--menu").saw("release 1 runs")


@case("U5", "plays what is installed and says so when GitHub is busy", windows=True)
def github_busy(test: Case) -> None:
    test.publish("first")
    test.launcher("ana", "--update").saw("release 1 is installed")
    test.github.busy = True
    test.launcher("ben", "--menu").saw("no release is installed yet")
    played = test.launcher("ana", "--menu")
    played.saw("GitHub is busy")
    played.saw("release 1 runs")


@case("U6", "says the disk is full, and plays the old release")
def disk_full(test: Case) -> None:
    test.publish("first")
    test.launcher("ana", "--update").saw("release 1 is installed")
    test.publish("second")
    disk = test.folder / "disk"
    disk.mkdir()
    launcher = [test.programs.program("launcher"), "--no-window", "--folder", disk, "--menu"]
    small = test.run([*small_disk(disk, test.player("ana"), 8_000_000), *launcher], "ana")
    small.saw("the disk is full")
    small.saw("release 1 runs")


@case("U6b", "plays the installed release on a disk with no byte left")
def no_byte_left(test: Case) -> None:
    test.publish("first")
    played = test.launcher("ana", "--menu")
    played.saw("release 1 runs")
    close_game(played)
    disk = test.folder / "disk"
    disk.mkdir()
    launcher = [test.programs.program("launcher"), "--no-window", "--folder", disk, "--menu"]
    fill = ["sh", "-c", 'cat /dev/zero > "$1/fill" 2> /dev/null; shift; exec "$@"', "sh", disk]
    test.run([*small_disk(disk, test.player("ana"), 0), *fill, *launcher], "ana").saw("release 1 runs")


@case("U6c", "leaves the installed releases whole when the disk takes no more files halfway")
def no_more_files(test: Case) -> None:
    for name in ("first", "second"):
        test.publish(name)
        test.launcher("ana", "--update").saw("is installed")
    test.publish("set only")
    folder, disk = test.player("ana"), test.folder / "disk"
    disk.mkdir()
    script = (
        'mount -t tmpfs -o size=2g,nr_inodes=$(($(find "$2" | wc -l) + 30)) none "$1" && cp -a "$2/." "$1" && "$3" --no-window --folder "$1" --update; '
        'cd "$1/releases" && find 1 2 -type f -size 0 | wc -l | sed "s/^/empty files /"'
    )
    updated = test.run(["unshare", "-rm", "sh", "-c", script, "sh", disk, folder, test.programs.program("launcher")], "ana")
    updated.saw("the disk is full")
    empty = sum(path.stat().st_size == 0 for path in (folder / "releases").rglob("*") if path.is_file())
    updated.saw(f"empty files {empty}\n")


def fill_disk(server: Running, disk: Path) -> None:
    fill = Path(f"/proc/{server.process.pid}/root{disk}/fill")
    with contextlib.suppress(OSError), fill.open("ab", buffering=0) as file:
        while True:
            file.write(bytes(4096))


def small_disk(disk: Path, folder: Path, room: int) -> list[str | Path]:
    """The start of a command that sees a copy of a folder on a disk of its own, with some bytes of room."""
    # A file takes whole pages there.
    size = sum(path.stat().st_size + 4096 for path in folder.rglob("*")) + room
    script = f'mount -t tmpfs -o size={size} none "$1" && cp -r "$2/." "$1" && shift 2 && exec "$@"'
    return ["unshare", "-rm", "sh", "-c", script, "sh", disk, folder]


@case("U7", "repairs a release with a file gone or changed", windows=True)
def repair(test: Case) -> None:
    test.publish("first")
    test.launcher("ana", "--update").saw("release 1 is installed")
    release = test.player("ana") / "releases/1"
    (release / GAME).unlink()
    (release / "lang/english.lng").write_text("not a language")
    played = test.launcher("ana", "--menu")
    played.saw("release 1 runs")
    expect((release / "lang/english.lng").stat().st_size > 1000, "the damaged file back")
    close_game(played)
    (release / GAME).write_bytes((release / GAME).read_bytes()[:100_000])
    test.launcher("ana", "--menu").saw("release 1 runs")


@case("U7b", "installs a release again when its manifest is gone, and leaves what is not its own", windows=True)
def lost_manifest(test: Case) -> None:
    test.publish("first")
    test.launcher("ana", "--update").saw("release 1 is installed")
    folder = test.player("ana")
    (folder / "releases/1/release.json").unlink()
    (folder / "releases/my copy").mkdir()
    kept = [folder / "releases/my copy/openttd.cfg", folder / "releases/notes.txt", folder / "downloads/mine.zip"]
    for path in kept:
        path.write_text("not the launcher's")
    command = [test.programs.program("launcher"), "--no-window", "--folder", "ana", "--name", "ana", "--menu"]
    test.run(command, "ana", cwd=test.folder).saw("release 1 runs")
    expect(is_whole(folder), "the release whole again")
    expect(all(path.exists() for path in kept), "the player's own files still there")


@case("I1", "leaves a release whole or absent when the launcher is killed at any moment", windows=True)
def killed_installs(test: Case) -> None:
    test.publish("first")
    delay = 0.02
    while True:
        updating = test.launcher("ana", "--update")
        time.sleep(delay)
        if updating.process.poll() is not None:
            break
        updating.process.kill()
        updating.ended()
        expect(not (test.player("ana") / "releases/1").exists() or is_whole(test.player("ana")), "a whole release or none")
        delay *= 1.5
    expect(is_whole(test.player("ana")), "a whole release in the end")
    left = [path.name for path in (test.player("ana") / "releases").iterdir()]
    expect(left == ["1"], f"nothing left behind, got {left}")


def press(screen: Screen, place: tuple[int, int]) -> None:
    """Click, and take the mouse away, since a button under it has another colour."""
    screen.wait_for(TITLE)
    screen.click(place)
    screen.move(NOWHERE)


@case("W1", "asks for a name and the server once, joins, and lets the game go on when the window closes", windows=True)
def first_start(test: Case) -> None:
    server = hosted(test)
    opened, screen = test.window("ana")
    screen.type("ana")
    screen.key("Tab")
    screen.type(f"127.0.0.1:{test.port}")
    off = screen.colour(JOIN)
    in_the_way = test.player("ana") / "server.txt.part"
    in_the_way.mkdir()
    screen.key("Return")
    time.sleep(1)
    expect(screen.colour(JOIN) == off, "the questions still there when the address cannot be saved")
    in_the_way.rmdir()
    screen.key("Return")
    until(lambda: screen.colour(JOIN) != off, "the buttons in place of the questions")
    up = screen.colour(JOIN)
    press(screen, JOIN)
    expect(company(server, "ana") == 1, "ana in company 1")
    # A game that ends in its first 5 seconds counts as one that does not start.
    time.sleep(6)
    kill(opened.game())
    until(lambda: screen.colour(JOIN) == up, "the button free again")
    screen.key("Return")
    expect(company(server, "ana") == 1, "ana back by the Enter key")
    game = opened.game()
    try:
        screen.close(TITLE)
        expect(opened.ended() == 0, "a clean end")
        time.sleep(2)
        expect(is_running(game), "the game still open")
        again, screen = test.window("ana")
        time.sleep(3)
        press(screen, OPEN)
        time.sleep(3)
        expect(not again.games(), "no second game")
    finally:
        kill(game)


@case("W2", "stops waiting at a second press, and does the other button when that is pressed", windows=True)
def change_of_mind(test: Case) -> None:
    test.publish("first")
    test.launcher("ana", "--update").saw("release 1 is installed")
    opened, screen = test.window("ana")
    up = screen.colour(JOIN)
    press(screen, JOIN)
    until(lambda: screen.colour(JOIN) != up, "the button held down")
    press(screen, JOIN)
    until(lambda: screen.colour(JOIN) == up, "the button up again")
    server = test.server()
    server.saw("is up on port")
    time.sleep(8)
    expect(not opened.games(), "no game after the second press")
    stop(server)

    test.publish("noting")
    press(screen, JOIN)
    until(lambda: screen.colour(JOIN) != up, "the button held down")
    press(screen, OPEN)
    started = test.player("ana") / "started.txt"
    until(lambda: started.exists() and started.read_text().strip().endswith("-X"), "the game opened without a server")


@case("W3", "opens its newer version with the button still pressed", windows=True)
def new_window(test: Case) -> None:
    own = test.folder / f"openttd-alive-launcher{SUFFIX}"
    shutil.copy(test.programs.program("launcher"), own)
    server = hosted(test)
    test.publish("new programs")
    _, screen = test.window("ana", "--name", "ana", "--server", f"127.0.0.1:{test.port}", "--join", program=own)
    expect(company(server, "ana") == 1, "ana in company 1")
    expect(own.read_bytes() == test.programs.program("launcher", 2).read_bytes(), "the new launcher in its place")
    expect(screen.shows(TITLE), "the window still open")


@case("W4", "closes the game and joins again when the server has moved to another release", windows=True)
def server_moves(test: Case) -> None:
    server = hosted(test, minute=0.5, pause="no")
    arguments = ["--name", "ana", "--server", f"127.0.0.1:{test.port}", "--join"]
    opened, screen = test.window("ana", *arguments, config=WINDOW_CONFIG)
    expect(company(server, "ana") == 1, "ana in company 1")
    old_game = opened.game()
    # The game's window opened over the bar.
    screen.wait_for(TITLE)
    time.sleep(1)
    plain = screen.colour(ACT)
    test.publish("second")
    server.saw("release 2 is up")
    until(lambda: screen.colour(ACT) != plain, "Close it and join in the bar")
    press(screen, ACT)
    until(lambda: not is_running(old_game), "the old game closed")
    expect(company(server, "ana") == 1, "ana back in company 1")


@case("W5", "goes on to the new address when it changes during a wait", windows=True)
def new_address(test: Case) -> None:
    server = hosted(test)
    _, screen = test.window("ana", "--name", "ana", "--server", f"127.0.0.1:{free_port()}", "--join")
    time.sleep(3)
    press(screen, SERVER)
    screen.key("ctrl+a")
    screen.type(f"127.0.0.1:{test.port}")
    screen.key("Return")
    expect(company(server, "ana") == 1, "ana in company 1")


def is_whole(folder: Path) -> bool:
    packs = json.loads((folder / "releases/1/release.json").read_text())["packs"]
    return all((folder / "releases/1" / file["path"]).stat().st_size == file["size"] for pack in packs for file in pack["files"])


@contextlib.contextmanager
def scratch(keep: bool) -> Iterator[Path]:
    work = Path(tempfile.mkdtemp(prefix="launcher_check_"))
    try:
        yield work
    finally:
        if keep:
            print(f"logs in {work}")
        else:
            shutil.rmtree(work)


def last_lines(log: Path) -> list[str]:
    """The end of what a program printed, for a failure that does not happen again."""
    lines = log.read_text(errors="replace").splitlines()
    return [line for line in lines if "percentage complete" not in line][-6:]


def run_case(programs: Programs, work: Path, names: str) -> bool:
    label, run = CASES[names]
    folder = work / names.replace(" ", "-")
    folder.mkdir()
    test = Case(folder, programs)
    started = time.monotonic()
    problem = ""
    try:
        run(test)
    except Failed as failure:
        problem = f"expected {failure}"
    except Exception:
        problem = traceback.format_exc(limit=-3)
    finally:
        test.stop()
        if problem:
            problem += "".join(f"\n      end of {one.log.name}: {line}" for one in test.running for line in last_lines(one.log))
        # About 100 MB a case, and the disk fills before the last one otherwise.
        for installed in folder.glob("*/releases"):
            shutil.rmtree(installed, ignore_errors=True)
    seconds = time.monotonic() - started
    print(f"{'FAIL' if problem else 'ok  '}  {names:14} {seconds:4.0f} s  {label}" + (f"\n      {problem}" if problem else ""), flush=True)
    return not problem


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("cases", nargs="*", help="only these, by any of their numbers")
    source = parser.add_mutually_exclusive_group()
    source.add_argument("--build", type=Path, default=ROOT / "jgrpp/build", help="the folder with the Linux game")
    source.add_argument("--release", type=Path, help="a folder with the files of a packed release, in place of a build")
    parser.add_argument("--windows-cases", action="store_true", default=WINDOWS, help="only the cases that run on Windows too")
    parser.add_argument("--keep", action="store_true", help="keep the logs and the saves")
    arguments = parser.parse_args()

    def lay_out(stage: Path) -> str:
        if arguments.release is not None:
            return stage_packed(stage, arguments.release, OS)
        stage_release(stage, arguments.build)
        return revision_of(arguments.build / GAME)

    known = [names for names in CASES if names in WINDOWS_CASES or not arguments.windows_cases]
    wanted = [names for names in known if not arguments.cases or set(names.split()) & set(arguments.cases)]
    # Windows has one screen, and only the window in front gets the keys.
    in_turn = [names for names in wanted if WINDOWS and names.startswith("W")]
    with scratch(arguments.keep) as work:
        programs = pack_releases(work, lay_out, arguments.windows_cases)
        one = functools.partial(run_case, programs, work)
        with ThreadPoolExecutor(AT_ONCE) as pool:
            results = list(pool.map(one, [names for names in wanted if names not in in_turn]))
        results += map(one, in_turn)
    print(f"{sum(results)} of {len(results)} ok")
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
