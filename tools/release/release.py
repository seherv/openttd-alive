"""Make a release. Friends' launchers and servers move to it by themselves.

  python3 tools/release/release.py NOTES [--try FOLDER] [--draft] [--breaks-worlds] [--over COMMIT]
  python3 tools/release/release.py NOTES --again NUMBER

NOTES is a text file that says what changed. Friends read it in the launcher. With --try all of it happens on this PC,
and nothing is sent. Without it, the public repo gets the committed code of both repos, GitHub builds the games, and the
release turns public once it passed its checks. docs/design/launcher-releases.md has every case.
"""

import argparse
import hashlib
import json
import subprocess
import sys
import tempfile
from collections.abc import Callable
from dataclasses import dataclass
from pathlib import Path

from hub import Build, Folder, GitHub, Hub, Stopped
from public_check import Finding, check_public, search, secrets_here, server_address
from release_check import TEST_AI, Failed, Move, Packed, Trial, WorldDoesNotLoad, try_out
from save_run import TEST_BASE, TEST_WORLD, check_same_play
from snapshot import ROOT, Snapshot, Sources, git, take_snapshot

sys.path.insert(0, str(ROOT / "tools/launcher"))
from stage import BUILT_SETS, revision_of, stage_games, stage_own_files

WORKFLOW_FILE = ".github/workflows/release-builds.yml"
GAME_SOURCES = ("jgrpp", WORKFLOW_FILE)
PROGRAM_SOURCES = (
    "tools/launcher/Cargo.toml", "tools/launcher/Cargo.lock", "tools/launcher/core", "tools/launcher/server",
    "tools/launcher/window", WORKFLOW_FILE,
)  # fmt: skip
# Friends on Windows host from the launcher.
PROGRAMS = {"linux": ("launcher", "server"), "windows": ("launcher",)}
SETS: tuple[str, ...] = tuple(str(path.parents[1].relative_to(ROOT)) for path in BUILT_SETS)
# What the files on this PC are made of, so a change not committed will ship without its source. The sets take from
# art/ every sheet and sound by its name.
INPUTS: tuple[str, ...] = (
    *SETS, ":(glob)art/**/*sprites*", ":(glob)art/**/*.wav", "tools/launcher", "tools/release", "tools/vehiclesets", "tools/roadset/front_reach.py",
    "tools/industrysets/vehicles.py", "tools/nmlc_badges.py", "tools/licences.sh", "CREDITS.md", "COPYING", ".github",
)  # fmt: skip
BREAKS_WORLDS = "Worlds from older versions do not open in this one."
BEST_PACKING = 19


@dataclass(frozen=True)
class Wish:
    notes: str
    again: int | None = None
    breaks_worlds: bool = False
    draft: bool = False


def check_sources(sources: Sources, systems: tuple[str, ...]) -> None:
    """Stop when this PC's files are not what the last commits would build."""
    if sources.moved:
        raise Stopped("another commit was made meanwhile, run the command again")
    if changed := git("status", "--porcelain", "--untracked-files=no", folder=sources.game):
        raise Stopped(f"the game has changes that are not committed:\n{changed}")
    if changed := git("status", "--porcelain", "--untracked-files=all", "--", *INPUTS, folder=sources.main):
        raise Stopped(f"these are part of a release and not committed:\n{changed}")
    stale = [
        name for name in SETS if subprocess.run(["make", "-q", "-C", sources.main / name], capture_output=True, timeout=120).returncode
    ]
    if stale:
        raise Stopped(f"not built since their last change: {', '.join(stale)}. Run make in each")
    if "windows" in systems:
        names = subprocess.run([ROOT / "tools/windows/macro_names.sh"], capture_output=True, text=True, check=True, timeout=60)
        if names.stdout:
            raise Stopped(f"these header lines use a name Windows takes for itself (docs/tools.md Windows build):\n{names.stdout}")


def prepare(stage: Path, sources: Sources, systems: tuple[str, ...]) -> None:
    """Take what this PC makes of a release, so nothing changed while GitHub builds gets into it."""
    check_sources(sources, systems)
    stage_own_files(stage, sources.main_commit, sources.game_commit)
    # Another session can change a file in between.
    check_sources(sources, systems)


def stop_at(findings: list[Finding]) -> None:
    if findings:
        raise Stopped("nothing was sent, since these belong in nothing public:\n" + "\n".join(map(str, findings)))


def stage_builds(stage: Path, builds: dict[str, Path], revision: str) -> None:
    built = revision_of(builds["game_linux"] / "openttd")
    if built != revision:
        raise Stopped(f"the Linux game says it is {built}, and the commit is {revision}")
    stage_games(stage, builds["game_linux"], builds.get("game_windows"))


@dataclass
class Maker:
    """One try at a release.

    Args:
        hub: GitHub, or the folder in its place.
        sources: The two repos.
        store: Where the public commit is put together.
        work: A scratch folder.
        prepare: Lays out this PC's own files for the packer, or stops when the last commits do not make them.
        stage: Adds the built games.
        check: Plays the packed files.
        compare: Plays the test save here too, and compares it with how it went on Windows.
    """

    hub: Hub
    sources: Sources
    store: Path
    work: Path
    prepare: Callable[[Path, Sources, tuple[str, ...]], None] = prepare
    stage: Callable[[Path, dict[str, Path], str], None] = stage_builds
    check: Callable[[Trial], None] = try_out
    compare: Callable[[Packed, Path, Path, Path], None] = check_same_play

    def make(self, wish: Wish) -> int:
        """Make the release and return its number."""
        notes = wish.notes.strip()
        if not notes:
            raise Stopped("the notes are empty, and friends read them in the launcher")
        stop_at(list(search("the notes", notes.encode(), secrets_here())))
        out = self.hub.numbers()
        last = self.fetch(out[0]) if out else None
        number = self.hub.next_number()

        build = snapshot = None
        if wish.again is None:
            self.prepare(self.work / "stage", self.sources, self.hub.systems)
            snapshot = self.public_commit()
            commit = checks = snapshot.commit
            builds = self.builds(snapshot, number, last)
            folders = self.hub.build(builds, snapshot, self.folder("builds"))
            build = folders["game_linux"]
            new = self.pack(number, folders, snapshot.revision)
        else:
            if last is None or wish.again not in out[1:]:
                raise Stopped(f"only a release from before the last one can go out again, and {wish.again} is none of them")
            commit = self.hub.commit(wish.again)
            # Its launcher is the last release's.
            checks = self.hub.commit(last.number)
            new = self.pack_again(number, self.fetch(wish.again), last)

        if wish.breaks_worlds:
            notes = f"{BREAKS_WORLDS}\n\n{notes}"
        print(f"checking release {number}", flush=True)
        self.play(new, last, build, wish)

        print(f"uploading release {number}", flush=True)
        draft = self.hub.draft(number, commit, list(new.files.values()), notes)
        self.try_on_windows(draft, new, checks, snapshot)
        if not wish.draft:
            self.hub.publish(draft, list(new.files.values()))
        return number

    def try_on_windows(self, draft: int, new: Packed, checks: str, snapshot: Snapshot | None) -> None:
        """Try the draft there, then see that its game plays on as the Linux one does.

        Args:
            draft: Its own id.
            new: Its files.
            checks: The commit whose check fits its launcher.
            snapshot: The commit with the test save that fits its game. None for an older release, which had all of this before.
        """
        windows = self.hub.try_on_windows(draft, checks, snapshot is not None, self.folder("windows"))
        if windows is None or snapshot is None:
            return
        print("playing the same world with the Linux game", flush=True)
        source = snapshot.export((*TEST_AI, TEST_BASE), self.work / "source")
        try:
            self.compare(new, source, windows, self.work)
        except Failed as failure:
            raise Stopped(f"the draft stays hidden, since its check expected {failure}") from failure

    def folder(self, name: str) -> Path:
        folder = self.work / name
        folder.mkdir()
        return folder

    def fetch(self, number: int) -> Packed:
        return Packed(self.hub.files(number, self.folder(f"release-{number}")))

    def public_commit(self) -> Snapshot:
        """The commit for the public repo, searched before it goes there."""
        snapshot = take_snapshot(self.sources, self.store)
        stop_at(check_public(snapshot))
        self.hub.push(snapshot)
        return snapshot

    def builds(self, snapshot: Snapshot, number: int, last: Packed | None) -> list[Build]:
        def key(sources: tuple[str, ...], core: int) -> str:
            made_of = [*(snapshot.source(path) for path in sources), str(core)]
            return hashlib.sha256("\n".join(made_of).encode()).hexdigest()[:16]

        core = self.core_version(snapshot, number, last)
        games = [Build(f"game_{system}", key(GAME_SOURCES, 0), core) for system in self.hub.systems]
        programs = [Build(f"programs_{system}", key(PROGRAM_SOURCES, core), core) for system in self.hub.systems]
        return games + programs

    def core_version(self, snapshot: Snapshot, number: int, last: Packed | None) -> int:
        """The release that first had these launcher and server programs. Those out there replace themselves when it grows."""
        if last is None:
            return number
        core = last.facts["core"]
        unchanged = all(self.hub.source(core, path) == snapshot.source(path) for path in PROGRAM_SOURCES)
        return core if unchanged else number

    def pack(self, number: int, builds: dict[str, Path], revision: str) -> Packed:
        stage, files = self.work / "stage", self.folder("files")
        self.stage(stage, builds, revision)
        programs = [
            f"{kind}:{system}:{builds[f'programs_{system}'] / f'openttd-alive-{kind}'}{'.exe' if system == 'windows' else ''}"
            for system in self.hub.systems
            for kind in PROGRAMS[system]
        ]
        packer = builds["programs_linux"] / "release_pack"
        command = [packer, stage, files, str(number), revision, str(BEST_PACKING), *programs]
        subprocess.run(command, check=True, timeout=1800)
        return Packed({path.name: path for path in files.iterdir()})

    def pack_again(self, number: int, old: Packed, last: Packed) -> Packed:
        """An older release's game and sets. The programs stay the newest, since those out there never go back."""
        programs = last.facts["programs"]
        facts = {**old.facts, "number": number, "core": last.facts["core"], "programs": programs}
        told = self.folder("again") / "release.json"
        told.write_text(json.dumps(facts, indent=2))
        packs = {name: path for name, path in old.files.items() if name.endswith(".pack")}
        return Packed({**packs, **{one["asset"]: last.files[one["asset"]] for one in programs}, told.name: told})

    def play(self, new: Packed, last: Packed | None, build: Path | None, wish: Wish) -> None:
        move = None
        if last is not None:
            save = self.work / Path(TEST_WORLD).name
            save.write_bytes(self.hub.read(last.number, TEST_WORLD))
            move = Move(last, save, wish.breaks_worlds)
        try:
            self.check(Trial(new, move, build, self.hub.for_other_pcs))
        except WorldDoesNotLoad as problem:
            assert last is not None
            told = f"a world of release {last.number} does not open in it: {problem}. "
            if wish.again is not None:
                raise Stopped(told + "Only a fixed release can follow") from problem
            raise Stopped(told + "Fix that, or say it is meant with --breaks-worlds") from problem


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("notes", type=Path, help="a text file that says what changed, for friends")
    parser.add_argument("--try", dest="stand_in", type=Path, metavar="FOLDER", help="use this folder in place of GitHub")
    parser.add_argument("--over", metavar="COMMIT", help="replace this commit on GitHub, which this command did not make")
    parser.add_argument("--draft", action="store_true", help="stop before the release turns public")
    kind = parser.add_mutually_exclusive_group()
    kind.add_argument("--again", type=int, metavar="NUMBER", help="put an older release out again, under a new number")
    kind.add_argument("--breaks-worlds", action="store_true", help="worlds of the last release are not meant to open in it")
    arguments = parser.parse_args()
    wish = Wish(arguments.notes.read_text(), arguments.again, arguments.breaks_worlds, arguments.draft)

    if server_address() is None:
        print("no launcher on this PC knows the server's address, so nothing is searched for it", file=sys.stderr)

    with tempfile.TemporaryDirectory(prefix="release_") as folder:
        work = Path(folder)
        stand_in = arguments.stand_in and arguments.stand_in.resolve()
        hub: Hub = Folder(stand_in, over=arguments.over) if stand_in else GitHub(over=arguments.over)
        store = stand_in / "public.git" if stand_in else work / "public.git"
        try:
            number = Maker(hub, Sources(), store, work).make(wish)
        except Stopped as reason:
            print(f"no release: {reason}", file=sys.stderr)
            return 1
    print(f"release {number} is {'a draft' if wish.draft else 'out'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
