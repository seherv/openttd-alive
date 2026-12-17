"""Check what hosting needs from the game: a returning player gets their company, and a world outlives a set update.

A dedicated server and headless clients run on this PC in a scratch folder. PEEPS_BINARY picks the game.

  python3 tools/launcher/host_check.py [scratch dir]
"""

import atexit
import os
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BINARY = Path(os.environ.get("PEEPS_BINARY", ROOT / "jgrpp/build/openttd"))
NEW_SET = ROOT / "trainset/build/peeps_trains.grf"
NEW_COMPANY = 254
SPECTATOR = 255
CLIENT_LINE = re.compile(r"Client #(\d+)\s+name: '(\w+)'\s+company: (\d+)")


def older_set() -> Path:
    """The last copy of the set play_sets.sh installed or backed up that differs from the built one."""
    installed = Path.home() / ".local/share/openttd/newgrf/peeps_trains.grf"
    backups = sorted(ROOT.glob("play/old_sets/before-*/peeps_trains.grf"), reverse=True)
    built = NEW_SET.read_bytes()
    for copy in (installed, *backups):
        if copy.exists() and copy.read_bytes() != built:
            return copy
    sys.exit("no older copy of the train set to test an update with")


def free_port() -> int:
    """A port nobody holds now, since two servers would share a fixed one and answer in turns."""
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


PORT = free_port()


@dataclass
class Game:
    folder: Path
    arguments: list[str]
    process: subprocess.Popen[str] = field(init=False)

    def __post_init__(self) -> None:
        command = [str(BINARY), "-c", str(self.folder / "openttd.cfg"), "-X", "-s", "null", "-m", "null", *self.arguments]
        self.log = self.folder / "log.txt"
        self.process = subprocess.Popen(
            command, stdin=subprocess.PIPE, stdout=self.log.open("a"), stderr=subprocess.STDOUT, text=True, cwd=self.folder
        )
        atexit.register(self.process.kill)

    def type(self, line: str) -> None:
        assert self.process.stdin is not None
        self.process.stdin.write(line + "\n")
        self.process.stdin.flush()

    def stop(self) -> None:
        if self.process.poll() is None:
            self.process.terminate()
        self.process.wait(timeout=30)

    def wait_for(self, text: str, seconds: float = 60) -> bool:
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if text in self.log.read_text(errors="replace"):
                return True
            time.sleep(0.2)
        return False


def make_folder(path: Path, name: str, extra: str = "") -> Path:
    (path / "newgrf").mkdir(parents=True)
    (path / "baseset").symlink_to(ROOT / "jgrpp/build/baseset")
    (path / "openttd.cfg").write_text(
        f"[version]\nini_version = 8\n[network]\nmax_companies = 2\nserver_game_type = local\n[game_creation]\nmap_x = 7\nmap_y = 7\n[gui]\nautosave_on_exit = true\n{extra}"
    )
    (path / "private.cfg").write_text(f"[network]\nclient_name = {name}\nserver_name = check\n")
    return path


def company_of(server: Game, name: str, seconds: float) -> int | None:
    """The company a player plays by the server's own list. SPECTATOR when they stay out of one, None when not let in."""
    end = time.monotonic() + seconds
    last_seen = None
    while time.monotonic() < end:
        server.type("clients")
        time.sleep(1)
        seen = [int(company) for _, who, company in CLIENT_LINE.findall(server.log.read_text(errors="replace")) if who == name]
        last_seen = seen[-1] if seen else None
        if last_seen is not None and last_seen < NEW_COMPANY:
            break
    return last_seen


def join(server: Game, folder: Path, name: str, seconds: float = 30, crash: bool = False, moves: tuple[int, ...] = ()) -> int | None:
    """Join as a player and leave again. Give the company they got first, before the server moves them through any others."""
    server.log.write_text("")
    client = Game(folder, ["-n", f"127.0.0.1:{PORT}", "-v", "null:until_exit"])
    company = company_of(server, name, seconds)
    if moves:
        ids = [client_id for client_id, who, _ in CLIENT_LINE.findall(server.log.read_text(errors="replace")) if who == name]
        # One script runs within a tick, so the server queues every move before the first one takes effect.
        script = server.folder / "scripts/moves.scr"
        script.parent.mkdir(exist_ok=True)
        script.write_text("".join(f"move {ids[-1]} {target}\n" for target in moves))
        server.type("exec scripts/moves.scr")
        time.sleep(2)
    if crash:
        client.process.kill()
    client.stop()
    time.sleep(2)
    return company


def host(folder: Path, save: Path | None = None) -> Game:
    world = ["-g", str(save)] if save else []
    server = Game(folder, ["-D", f"127.0.0.1:{PORT}", *world])
    for _ in range(60):
        server.type("clients")
        if server.wait_for("Client #1", seconds=1):
            return server
    server.stop()
    sys.exit(f"the server did not start, see {server.log}")


def save_world(server: Game, name: str) -> Path:
    server.type(f"save {name}")
    server.wait_for(f"saved to '{name}.sav'")
    server.stop()
    return server.folder / f"save/{name}.sav"


def play_alone(folder: Path, world: Path, name: str) -> Path:
    """Open a world in single player and save it again at once."""
    script = folder / "scripts/game_start.scr"
    script.parent.mkdir(exist_ok=True)
    script.write_text(f"save {name}\nquit\n")
    Game(folder, ["-g", str(world), "-v", "null:until_exit"]).process.wait(timeout=60)
    script.unlink()
    return folder / f"save/{name}.sav"


def crash_with_bare_config(folder: Path, world: Path) -> bool:
    """Whether a first start with an empty config that crashes leaves the player's key where the next start reads it."""
    (folder / "openttd.cfg").write_text("")
    (folder / "private.cfg").unlink()
    game = Game(folder, ["-g", str(world), "-v", "null:until_exit"])
    secrets = folder / "secrets.cfg"
    for _ in range(100):
        if secrets.exists() and "ini_version" in (folder / "openttd.cfg").read_text():
            break
        time.sleep(0.2)
    game.process.kill()
    game.process.wait(timeout=30)
    return secrets.exists() and "ini_version" in (folder / "openttd.cfg").read_text()


def check(label: str, passed: bool, detail: str = "") -> bool:
    print(f"{'ok  ' if passed else 'FAIL'}  {label}{'  ' + detail if detail else ''}")
    return passed


def main() -> int:
    scratch = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(tempfile.mkdtemp(prefix="host_check_"))
    scratch.mkdir(parents=True, exist_ok=True)
    set_line = "[newgrf]\npeeps_trains.grf =\n"
    host_folder = make_folder(scratch / "host", "host", set_line)
    anna, bert, carl = (make_folder(scratch / name, name) for name in ("anna", "bert", "carl"))
    old_set = older_set()
    for folder in (host_folder, anna, bert, carl):
        shutil.copy(old_set, folder / "newgrf/peeps_trains.grf")

    server = host(host_folder)
    first = join(server, anna, "anna", crash=True)
    again = join(server, anna, "anna")
    results = [check("a player whose game was killed gets their company back", first == 1 and again == 1, f"{first}, {again}")]
    other = join(server, bert, "bert")
    results.append(check("another player gets a new one", other == 2, f"{other}"))
    moved = join(server, anna, "anna", moves=(2, 1))
    after_moves = join(server, anna, "anna")
    results.append(check("two moves in one go leave a player in the last one", moved == 1 and after_moves == 1, f"{after_moves}"))
    full = join(server, anna, "anna")
    results.append(check("a returning player gets theirs with the company list full", full == 1, f"{full}"))
    refused = join(server, carl, "carl", seconds=15)
    results.append(check("a new player is refused then", refused is None, f"{refused}"))
    server.type("company_pw 2 secret")
    server.wait_for("password changed")
    locked = join(server, bert, "bert", seconds=15)
    results.append(check("a company with a password waits for it", locked == SPECTATOR, f"{locked}"))
    world = save_world(server, "before")

    for folder in (host_folder, anna, bert):
        shutil.copy(NEW_SET, folder / "newgrf/peeps_trains.grf")
    server = host(host_folder, world)
    back = join(server, anna, "anna")
    results.append(check("a world loads with a newer set, and its player is back", back == 1, f"{back}"))
    still_locked = join(server, bert, "bert", seconds=15)
    results.append(check("a company's password holds in the loaded world", still_locked == SPECTATOR, f"{still_locked}"))
    server.stop()

    shutil.copy(NEW_SET, carl / "newgrf/peeps_trains.grf")
    server = host(host_folder, play_alone(carl, world, "carls"))
    owner = join(server, carl, "carl")
    results.append(check("a world played alone and then hosted knows its player", owner == 1, f"{owner}"))
    server.stop()
    annas = play_alone(anna, world, "annas")
    unlocked = host(host_folder, play_alone(bert, annas, "berts"))
    unlocked.type('company_pw 2 "*"')
    unlocked.wait_for("password cleared")
    friend = join(unlocked, bert, "bert")
    results.append(check("a friend who opens a player's save stays in their own company", friend == 2, f"{friend}"))
    unlocked.stop()

    dora = make_folder(scratch / "dora", "dora")
    shutil.copy(NEW_SET, dora / "newgrf/peeps_trains.grf")
    results.append(check("a crash in the first start keeps the player's key", crash_with_bare_config(dora, world)))
    print(f"logs in {scratch}")
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
