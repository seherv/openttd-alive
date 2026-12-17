"""Play the test save in a release, so the games of both systems can be compared month by month."""

import os
import shutil
import subprocess
import sys
from pathlib import Path

from release_check import TEST_AI, Packed, case, expect
from snapshot import ROOT

sys.path.insert(0, str(ROOT / "tools"))
import test_logs
from system import GAME

MONTHS = 2
TEST_BASE = "tools/testbase"
TEST_WORLD = f"{TEST_BASE}/standing.sav"
# What `log_lines` of tools/testlib.sh has every test log.
LOGGED = ("getdate", "peeps_info", "peeps_check", "peeps_farm check", "companies", "peeps_digest")
START = ("setting economy.day_length_factor 76", "schedule on-next-calendar-month scripts/m1.scr")
TIME_LIMIT = 45 * 60


def write_scripts(scripts: Path) -> None:
    """Each month's console lines, as `month_scripts` of tools/testlib.sh chains them."""
    scripts.mkdir()
    lines = {"game_start": START}
    for month in range(1, MONTHS + 1):
        follows = "quit" if month == MONTHS else f"schedule on-next-calendar-month scripts/m{month + 1}.scr"
        lines[f"m{month}"] = (f"script m{month}.txt", *LOGGED, "script", "peeps_info reset", follows)
    for name, content in lines.items():
        (scripts / f"{name}.scr").write_text("\n".join(content) + "\n", newline="\n")


def play_save(new: Packed, source: Path, folder: Path) -> Path:
    """Install a release with its own launcher, play the save of a source tree in it, and return the folder with the logs."""
    test = case(folder, {"new": new})
    try:
        test.publish("new")
        data = test.player("ana") / "data"
        installing = test.launcher("ana", "--update", program=new.program("launcher", folder))
        expect(installing.ended(600) == 0, "the release installed")
    finally:
        test.stop()

    shutil.copy(source / TEST_BASE / "x.cfg", data / "openttd.cfg")
    for path in TEST_AI:
        shutil.copytree(source / path, data / "ai" / Path(path).name)
    write_scripts(data / "scripts")
    game = data.parent / f"releases/{new.number}" / GAME
    command = [game, "-x", "-X", "-c", data / "openttd.cfg", "-g", source / TEST_WORLD, "-v", "null:until_exit", "-s", "null", "-m", "null"]
    with (data / "run.log").open("wb") as log:
        environment = {**os.environ, "PEEPS_TEST": "1"}
        played = subprocess.run(command, cwd=data, stdout=log, stderr=subprocess.STDOUT, env=environment, timeout=TIME_LIMIT)
    problems = test_logs.check(data, MONTHS, played.returncode, None)
    expect(not problems, f"the test save to play for {MONTHS} months:\n" + "\n".join(problems))
    return data


def check_same_play(new: Packed, source: Path, windows: Path, work: Path) -> None:
    """Play the save here too, and compare with the logs of GitHub's Windows."""
    here = play_save(new, source, work / "save-run")
    problems = test_logs.compare(here, windows, "same", MONTHS)
    expect(not problems, "both systems' games to play alike:\n" + "\n".join(problems))
