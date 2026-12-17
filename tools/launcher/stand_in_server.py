"""Stands in for the server program, which runs only on Linux, in the launcher's checks on Windows.

  python3 tools/launcher/stand_in_server.py --launcher PROGRAM --folder FOLDER

It hosts the newest release, moves to a newer one, and takes console lines, with the server program's options and words.
A dedicated server on Windows shows its console in a window and nowhere else, so this one speaks to it by the admin port.
"""

import argparse
import configparser
import contextlib
import os
import queue
import shutil
import signal
import socket
import struct
import subprocess
import sys
import threading
import time
from collections.abc import Iterator
from dataclasses import dataclass, field
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from system import GAME, SUFFIX, WINDOWS

PASSWORD = "check"
# Packets of the admin port, as tcp_admin.h counts them.
JOIN, CONSOLE_LINE = 0, 5
WELCOME, CONSOLE_ANSWER = 104, 120
START_TIME = 300


def say(text: str) -> None:
    print(text, flush=True)


def read_settings(*paths: Path) -> configparser.ConfigParser:
    """The game's kind of settings files, where a later one wins."""
    settings = configparser.ConfigParser(allow_no_value=True, delimiters=("=",), interpolation=None, strict=False)
    settings.optionxform = str  # ty: ignore[invalid-assignment]
    settings.read(paths, encoding="utf-8")
    return settings


def write_settings(path: Path, settings: configparser.ConfigParser) -> None:
    with path.open("w", encoding="utf-8", newline="\n") as file:
        settings.write(file)


def send(line: socket.socket, kind: int, *texts: str) -> None:
    body = bytes([kind]) + b"".join(text.encode() + b"\0" for text in texts)
    line.sendall(struct.pack("<H", len(body) + 2) + body)


def packets(line: socket.socket) -> Iterator[tuple[int, bytes]]:
    """Each packet's kind and content, until the game ends."""
    stream = line.makefile("rb")
    with contextlib.suppress(OSError):
        while len(size := stream.read(2)) == 2:
            packet = stream.read(int.from_bytes(size, "little") - 2)
            yield packet[0], packet[1:]


def print_answers(answers: Iterator[tuple[int, bytes]]) -> None:
    for kind, content in answers:
        if kind == CONSOLE_ANSWER:
            # The colour comes first.
            say(content[2:].rstrip(b"\0").decode(errors="replace"))


@dataclass(frozen=True)
class Playing:
    """A game that hosts a world, and the line to its admin port."""

    process: subprocess.Popen[bytes]
    line: socket.socket
    answers: Iterator[tuple[int, bytes]]


@dataclass
class Host:
    folder: Path
    launcher: Path
    port: int = field(init=False)
    pause: bool = field(init=False)
    typed: queue.Queue[str] = field(default_factory=queue.Queue)

    def __post_init__(self) -> None:
        owner = read_settings(self.folder / "server.cfg")["server"]
        self.port, self.pause = int(owner["port"]), owner["pause_when_empty"] == "yes"

    def install(self) -> int:
        """Install the newest release, and return its number."""
        command = [self.launcher, "--no-window", "--folder", self.folder, "--update"]
        told = subprocess.run(command, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=600).stdout
        say(told.rstrip())
        return max(int(path.name) for path in (self.folder / "releases").iterdir() if path.name.isdigit())

    def prepare(self, release: Path, admin_port: int) -> Path:
        """Write the game's files as the server program does, and return the first of them."""
        config = self.folder / "data/openttd.cfg"
        settings = read_settings(release / "defaults.cfg", config)
        for section in ("network", "gui"):
            if section not in settings:
                settings.add_section(section)
        own = {
            "server_game_type": "local",
            "min_active_clients": "1" if self.pause else "0",
            "server_admin_port": str(admin_port),
            "allow_insecure_admin_login": "true",
        }
        settings["network"].update(own)
        settings["gui"]["autosave_on_exit"] = "true"
        write_settings(config, settings)
        (config.parent / "private.cfg").write_text("[network]\nserver_name = check\nclient_name = check\n")
        (config.parent / "secrets.cfg").write_text(f"[network]\nadmin_password = {PASSWORD}\n")
        return config

    def start(self, number: int) -> Playing:
        """Start a release on the last world, or a new one, and wait until it plays."""
        release = self.folder / f"releases/{number}"
        with socket.socket() as probe:
            probe.bind(("127.0.0.1", 0))
            admin_port = probe.getsockname()[1]
        config = self.prepare(release, admin_port)
        world = config.parent / "save/autosave/exit.sav"
        command = [release / GAME, "-D", f"127.0.0.1:{self.port}", "-c", config, "-X", *(["-g", world] if world.exists() else [])]
        hidden = None
        if WINDOWS:
            hidden = subprocess.STARTUPINFO(dwFlags=subprocess.STARTF_USESHOWWINDOW, wShowWindow=subprocess.SW_HIDE)  # ty: ignore[unresolved-attribute]
        with (self.folder / "game.log").open("ab") as log:
            game = subprocess.Popen(
                command, cwd=config.parent, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT, startupinfo=hidden
            )
        until = time.monotonic() + START_TIME
        while game.poll() is None and time.monotonic() < until:
            with contextlib.suppress(OSError):
                line = socket.create_connection(("127.0.0.1", admin_port), timeout=START_TIME)
                send(line, JOIN, PASSWORD, "check", "1")
                answers = packets(line)
                # The game answers only once the world is there.
                if any(kind == WELCOME for kind, _ in answers):
                    line.settimeout(None)
                    return Playing(game, line, answers)
            time.sleep(0.2)
        game.kill()
        sys.exit(f"the game did not start, see {self.folder / 'game.log'}")

    def host(self, number: int, look_every: float) -> int | None:
        """Play a release until the game ends, and return the newer one to go on with, if that is why."""
        playing = self.start(number)
        game = playing.process
        say(f"release {number} is up on port {self.port}")
        threading.Thread(target=print_answers, args=(playing.answers,), daemon=True).start()
        newer = None
        next_look = time.monotonic() + look_every
        while game.poll() is None:
            with contextlib.suppress(queue.Empty, OSError):
                send(playing.line, CONSOLE_LINE, self.typed.get(timeout=0.2))
            if newer is None and time.monotonic() > next_look:
                next_look += look_every
                latest = self.install()
                if latest > number:
                    newer = latest
                    self.typed.put("quit")
        if game.returncode != 0:
            sys.exit(f"the game crashed, see {self.folder / 'game.log'}")
        return newer


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--launcher", type=Path, required=True, help="the launcher that installs the releases")
    parser.add_argument("--folder", type=Path, required=True)
    arguments = parser.parse_args()
    # It replaces itself when a release brings a newer one.
    own = arguments.folder / f"installer{SUFFIX}"
    shutil.copy(arguments.launcher, own)
    host = Host(arguments.folder, own)
    signal.signal(signal.SIGTERM, lambda *_: host.typed.put("quit"))
    threading.Thread(target=lambda: [host.typed.put(line.rstrip("\n")) for line in sys.stdin], daemon=True).start()

    # The server program looks every 15 minutes, and a test says how long one lasts.
    look_every = 15 * float(os.environ.get("OPENTTD_ALIVE_TEST_MINUTE", "60"))
    number: int | None = host.install()
    while number is not None:
        number = host.host(number, look_every)


if __name__ == "__main__":
    main()
