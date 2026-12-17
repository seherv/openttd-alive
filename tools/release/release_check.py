"""Install and play a packed release on this PC before anyone else can get it, with the programs it brings."""

import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
from dataclasses import dataclass
from functools import cached_property
from pathlib import Path

from hub import Stopped
from snapshot import ROOT

sys.path.insert(0, str(ROOT / "tools/launcher"))
from launcher_check import (
    FOLDER_NAME, PLAIN_LAND, TEST_CONFIG, Case, Failed, Programs, Running, close_game, company, expect, stop, until,
)  # fmt: skip
from system import FILES_VARIABLE, OS, SUFFIX, WINDOWS

# The AI of the save's other companies, and its libraries.
TEST_AI = ("tools/ai/PeepsAI", "tools/ai/library")
# The oldest Linux a friend or a VPS can have, from 2018.
OLDEST_GLIBC = (2, 28)
# A 1024 map takes a minute to load on a busy PC.
WORLD_PATIENCE = 300
# Seconds a minute of the server program lasts. It gives a world 10 minutes to open, so a shorter one fails a busy PC.
MINUTE = 6
# The server looks for a release every 15 minutes, then downloads it.
LOOK_PATIENCE = 15 * MINUTE + 90


class WorldDoesNotLoad(Exception):
    """A world of the last release does not open in this one."""


@dataclass(frozen=True)
class Packed:
    """Everything a release uploads, by name."""

    files: dict[str, Path]

    @cached_property
    def facts(self) -> dict:
        return json.loads(self.files["release.json"].read_text())

    @property
    def number(self) -> int:
        return self.facts["number"]

    def program(self, kind: str, folder: Path) -> Path:
        """This system's program of a kind, in a folder where it can run and replace itself."""
        named = next(one["asset"] for one in self.facts["programs"] if (one["kind"], one["os"]) == (kind, OS))
        target = folder / f"{Path(named).stem}-{self.number}{SUFFIX}"
        shutil.copyfile(self.files[named], target)
        target.chmod(0o755)
        return target


@dataclass(frozen=True)
class Move:
    """What has to go on from the last release to the new one.

    Args:
        last: The release that is out.
        save: A world of it.
        breaks_worlds: Whether that world is not meant to open in the new one. Its server then stays on the last.
    """

    last: Packed
    save: Path
    breaks_worlds: bool


@dataclass(frozen=True)
class Trial:
    """A release to try before it goes out.

    Args:
        new: The release.
        move: None when no release is out.
        build: The folder of the Linux game, for the launcher's own check. None when it was not built now.
        for_other_pcs: Whether the Linux files must run on an older system.
    """

    new: Packed
    move: Move | None
    build: Path | None
    for_other_pcs: bool


def check_core(program: Path, core: int) -> None:
    answer = subprocess.run([program, "--core"], capture_output=True, text=True, timeout=30).stdout.strip()
    expect(answer == str(core), f"{program.name} to be core {core}, it says {answer!r}")


def check_glibc(new: Packed, folder: Path) -> None:
    """Every Linux file must run on an older system than this PC."""
    files = [new.program(kind, folder) for kind in ("launcher", "server")]
    pack = next(pack for pack in new.facts["packs"] if pack["name"] == "game-linux")
    unpacked = folder / "game"
    with subprocess.Popen(["zstd", "-dc", new.files[f"{pack['sha256']}.pack"]], stdout=subprocess.PIPE) as zstd:
        assert zstd.stdout is not None
        with tarfile.open(fileobj=zstd.stdout, mode="r|") as archive:
            archive.extractall(unpacked, filter="data")
    files += [path for path in unpacked.rglob("*") if path.is_file()]
    for path in files:
        needs = subprocess.run(["objdump", "-p", path], capture_output=True, text=True, check=True, timeout=60).stdout
        newest = max((tuple(map(int, version.split("."))) for version in re.findall(r"GLIBC_([\d.]+)", needs)), default=(0,))
        expect(newest <= OLDEST_GLIBC, f"{path.name} to run with glibc 2.28, it needs {'.'.join(map(str, newest))}")


def case(folder: Path, releases: dict[str, Packed]) -> Case:
    folder.mkdir()
    programs = Programs(folder, {name: packed.files for name, packed in releases.items()})
    if WINDOWS:
        # The server program runs only on Linux, so a stand-in hosts there with the launcher's help.
        programs.installer = next(iter(releases.values())).program("launcher", folder)
    return Case(folder, programs)


def check_first_install(new: Packed, folder: Path) -> None:
    """Host a new world, and join it with a launcher that has nothing but the server's address."""
    test = case(folder, {"new": new})
    try:
        test.publish("new")
        # A friend's new world comes from the mod's own land generator.
        config = test.player("host") / "data/openttd.cfg"
        config.write_text(config.read_text().replace(PLAIN_LAND, ""))
        server = test.server(program=None if WINDOWS else new.program("server", folder))
        server.saw(f"release {new.number} is up on port", WORLD_PATIENCE)
        # In the launcher's own place, which no other case looks at.
        theirs = folder / "ana"
        (theirs / FOLDER_NAME / "data").mkdir(parents=True)
        (theirs / FOLDER_NAME / "data/openttd.cfg").write_text(TEST_CONFIG)
        joining = [new.program("launcher", folder), "--no-window", "--name", "ana", "--server", f"127.0.0.1:{test.port}", "--join"]
        friend = test.run(joining, "ana", variables={**os.environ, FILES_VARIABLE: str(theirs)})
        friend.saw(f"release {new.number} runs")
        expect(company(server, "ana") == 1, "a friend in company 1 of a new world")
        close_game(friend)
        stop(server)
    finally:
        test.stop()


def wait_for_world(server: Running, number: int) -> None:
    """Wait until a server plays its world in a release.

    Raises:
        WorldDoesNotLoad: It went back to the release before.
    """
    up, back = f"release {number} is up on port", f"in release {number}, back to release"
    until(lambda: up in server.text() or back in server.text(), f"release {number} to open the world", WORLD_PATIENCE)
    if back in server.text():
        reason = next(line for line in server.text().splitlines() if back in line)
        raise WorldDoesNotLoad(reason.partition(" in release ")[0])


def check_move(new: Packed, move: Move, folder: Path) -> None:
    """Host a world with the last release's own programs, then let both sides move to the new release by themselves."""
    last = move.last
    test = case(folder, {"new": new, "last": last})
    try:
        test.publish("last")
        for folder_of_ai in TEST_AI:
            shutil.copytree(ROOT / folder_of_ai, test.player("host") / "data/ai" / Path(folder_of_ai).name)
        host = last.program("server", folder)
        server = test.server("--save", move.save, minute=MINUTE, program=host)
        server.saw(f"release {last.number} is up on port", WORLD_PATIENCE)
        launcher = last.program("launcher", folder)
        friend = test.launcher("ana", "--join", program=launcher)
        friend.saw(f"release {last.number} runs")
        theirs = company(server, "ana")

        test.publish("new")
        server.saw(f"release {new.number} is ready", LOOK_PATIENCE)
        plays = new.number
        try:
            wait_for_world(server, new.number)
        except WorldDoesNotLoad:
            if not move.breaks_worlds:
                raise
            server.saw(f"release {last.number} is up on port", WORLD_PATIENCE)
            plays = last.number
        close_game(friend)
        back = test.launcher("ana", "--join", knows_server=True, program=launcher)
        back.saw(f"release {plays} runs")
        ours = company(server, "ana")
        expect(ours == theirs, f"the friend back in company {theirs}, they are in {ours}")
        close_game(back)
        stop(server)
        for program in (host, launcher):
            check_core(program, new.facts["core"])
    finally:
        test.stop()


def check_launcher(build: Path) -> None:
    """Every launcher and server case, with this game."""
    command = [sys.executable, ROOT / "tools/launcher/launcher_check.py", "--build", build]
    # Its output goes straight to the terminal, since it runs for minutes.
    if subprocess.run(command, timeout=1800).returncode != 0:
        raise Stopped("the launcher's check did not pass, what failed is in its lines above")


def try_out(trial: Trial) -> None:
    """Play a release as a first install and, when one is out, as an update of it.

    Raises:
        WorldDoesNotLoad: The last release's world does not open in this one, and should.
        Stopped: Something else is wrong, in words.
    """
    new, move = trial.new, trial.move
    work = Path(tempfile.mkdtemp(prefix="release_check_"))
    try:
        for kind in ("launcher", "server"):
            check_core(new.program(kind, work), new.facts["core"])
        if trial.for_other_pcs:
            check_glibc(new, work)
        print("a first install, hosting and joining", flush=True)
        check_first_install(new, work / "first-install")
        if move is not None:
            print(f"a world and a friend moving over from release {move.last.number}", flush=True)
            check_move(new, move, work / "move")
        if trial.build is not None:
            print("every case of the launcher and the server program, about 4 minutes", flush=True)
            check_launcher(trial.build)
    except Failed as failure:
        raise Stopped(f"the release does not pass its check, which expected {failure}, logs in {work}") from failure
    except WorldDoesNotLoad:
        shutil.rmtree(work)
        raise
    shutil.rmtree(work)
