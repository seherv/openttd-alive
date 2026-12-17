"""Lay out a release, one folder for each pack, so an update downloads only the packs that changed.

  python3 tools/launcher/stage.py STAGE --linux BUILD [--windows FOLDER] [--sets FOLDER]

Most of it is links to the real files. core/src/bin/release_pack.rs packs them.
"""

import argparse
import json
import shutil
import subprocess
import sys
import tarfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from crate_licences import crate_licences

ROOT = Path(__file__).resolve().parents[2]
BASESET = Path("/usr/share/openttd/baseset")
ITL_HOUSES = Path.home() / ".local/share/openttd/content_download/newgrf/54540301-ITL_Houses-2.3.tar"
BUILT_SETS = (
    ROOT / "industryset/build/peeps_industries.grf",
    ROOT / "houseset/build/peeps_houses.grf",
    ROOT / "vehicleset/build/peeps_road_vehicles.grf",
    ROOT / "trainset/build/peeps_trains.grf",
    ROOT / "shipset/build/peeps_ships.grf",
    ROOT / "aircraftset/build/peeps_aircraft.grf",
    ROOT / "roadset/build/peeps_roads.grf",
)
LIBRARY_LICENCES = "licences/licences/libraries"
# Scripts and worlds for upstream's own tests.
LEFT_OUT = {"regression", "stationlist", "gs", "gs_compat"}


def link(source: Path, target: Path) -> None:
    target.parent.mkdir(parents=True, exist_ok=True)
    target.symlink_to(source.resolve())


def copy(source: Path, target: Path) -> None:
    """For a file that another session can change before it is packed."""
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, target)


def link_tree(source: Path, target: Path, pattern: str = "*") -> None:
    for path in sorted(source.rglob(pattern)):
        if path.is_file() and not LEFT_OUT & set(path.relative_to(source).parts):
            link(path, target / path.relative_to(source))


def stage_base(stage: Path) -> None:
    """The system's OpenGFX, OpenSFX and OpenMSX, which change about once a year."""
    for path in sorted([*BASESET.glob("ogfx*.grf"), BASESET / "opengfx.obg", *BASESET.glob("opensfx-*.tar")]):
        link(path, stage / "base/baseset" / path.name)
    for folder in sorted(BASESET.glob("openmsx-*")):
        link_tree(folder, stage / "base/baseset" / folder.name)


def stage_sets(stage: Path, sets: tuple[Path, ...]) -> None:
    for path in sets:
        copy(path, stage / f"set-{path.stem}" / "newgrf" / path.name)
    houses = stage / "set-itl_houses/newgrf"
    houses.mkdir(parents=True)
    with tarfile.open(ITL_HOUSES) as archive:
        archive.extractall(houses, filter="data")


def stage_game(stage: Path, build: Path) -> None:
    """The Linux game without its debug symbols, and the files every system's game shares."""
    game = stage / "game-linux/openttd"
    game.parent.mkdir(parents=True)
    subprocess.run(["strip", "-o", str(game), str(build / "openttd")], check=True, timeout=120)
    # Only GitHub's build brings libraries, since one made here uses this PC's.
    link_tree(build / "lib", stage / "game-linux/lib")
    link_tree(build / "lang", stage / "shared/lang", "*.lng")
    # A link there is the system's OpenGFX, which the base pack has.
    for path in sorted((build / "baseset").iterdir()):
        if path.is_file() and not path.is_symlink():
            link(path, stage / "shared/baseset" / path.name)
    for folder in ("ai", "game", "scripts"):
        link_tree(build / folder, stage / "shared" / folder)


def stage_windows(stage: Path, folder: Path) -> None:
    for path in sorted([*folder.glob("*.exe"), *folder.glob("*.dll")]):
        link(path, stage / "game-windows" / path.name)


def stage_own_files(stage: Path, commit: str, game_commit: str, sets: tuple[Path, ...] = BUILT_SETS) -> None:
    """Everything but the games, as it is now.

    Args:
        commit: This repo's commit to take the licences from.
        game_commit: The game's.
    """
    stage.mkdir(parents=True)
    stage_base(stage)
    stage_sets(stage, sets)
    copy(ROOT / "tools/launcher/defaults.cfg", stage / "settings/defaults.cfg")
    subprocess.run([ROOT / "tools/licences.sh", stage / "licences", game_commit, commit], check=True, timeout=60)
    libraries = stage / LIBRARY_LICENCES
    libraries.mkdir()
    (libraries / "launcher.txt").write_text(crate_licences())


def stage_games(stage: Path, linux: Path, windows: Path | None = None) -> None:
    """The games, each with the licences of the libraries in it."""
    stage_game(stage, linux)
    link_tree(linux / "licences/libraries", stage / LIBRARY_LICENCES / "linux")
    if windows is not None:
        stage_windows(stage, windows)
        link_tree(windows / "licences/libraries", stage / LIBRARY_LICENCES / "windows")


def stage_release(stage: Path, linux: Path, windows: Path | None = None, sets: tuple[Path, ...] = BUILT_SETS) -> None:
    stage_own_files(stage, "HEAD", revision_of(linux / "openttd").rpartition("-g")[2], sets)
    stage_games(stage, linux, windows)


def stage_packed(stage: Path, files: Path, system: str) -> str:
    """Unpack the files of a packed release for one system, as they were laid out, and return its game's revision."""
    facts = json.loads((files / "release.json").read_text())
    for pack in facts["packs"]:
        if pack["os"] in ("any", system):
            with tarfile.open(files / f"{pack['sha256']}.pack", "r:zst") as archive:
                archive.extractall(stage / pack["name"], filter="data")
    return facts["revision"]


def revision_of(game: Path) -> str:
    """The game's revision, which ends in the commit a server is matched by."""
    answer = subprocess.run([game, "-h"], capture_output=True, text=True, timeout=30).stdout
    revision = answer.splitlines()[0].removeprefix("OpenTTD ")
    if revision.endswith("-m"):
        sys.exit(f"the game's revision is {revision}: commit every change and build it again")
    return revision


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("stage", type=Path)
    parser.add_argument("--linux", type=Path, required=True, help="the build folder of the Linux game")
    parser.add_argument("--windows", type=Path, help="a folder with the Windows game")
    arguments = parser.parse_args()
    stage_release(arguments.stage, arguments.linux, arguments.windows)


if __name__ == "__main__":
    main()
