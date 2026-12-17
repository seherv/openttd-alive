"""Try a release on Windows, on one of GitHub's PCs. .github/workflows/windows-check.yml runs it.

  python tools/release/windows_check.py RELEASE WORK OUT [--whole]

RELEASE has the files of the release, WORK is a scratch folder, and OUT gets the logs and pictures. --whole adds every
case of the launcher and the test save, which a release that only goes out again had before.
"""

import argparse
import os
import shutil
import subprocess
import sys
import traceback
from collections.abc import Callable
from pathlib import Path

from PIL import Image, ImageChops, ImageStat
from release_check import Failed, Packed, check_core, check_first_install, expect
from save_run import play_save
from snapshot import ROOT

ICON = ROOT / "tools/launcher/window/assets/icon/32.png"
# Explorer draws half clear edges a little differently, out of 255.
ICON_DIFFERENCE = 12
KEPT = ("*.log", "*.png", "m*.txt")


def check_icon(launcher: Path, work: Path) -> None:
    """The file must show the launcher's icon in a folder."""
    shown = work / "icon.png"
    take = f"[Drawing.Icon]::ExtractAssociatedIcon('{launcher}').ToBitmap().Save('{shown}')"
    script = f"$ErrorActionPreference = 'Stop'; Add-Type -AssemblyName System.Drawing; {take}"
    subprocess.run(["powershell", "-NoProfile", "-Command", script], check=True, timeout=120)
    ground = Image.new("RGBA", (32, 32), "#808080")
    pictures = [Image.alpha_composite(ground, Image.open(path).convert("RGBA")).convert("RGB") for path in (shown, ICON)]
    means = ImageStat.Stat(ImageChops.difference(*pictures)).mean
    expect(max(means) < ICON_DIFFERENCE, f"our icon on the launcher, it differs by {max(means):.0f}")


def check_cases(release: Path, work: Path) -> None:
    """The output goes straight to the run's log, and each case makes its folder in `work`."""
    command = [sys.executable, ROOT / "tools/launcher/launcher_check.py", "--release", release, "--keep"]
    environment = {**os.environ, "TEMP": str(work), "TMP": str(work)}
    expect(subprocess.run(command, env=environment, timeout=3600).returncode == 0, "every case of the launcher to pass, see its lines above")


def keep(work: Path, out: Path) -> None:
    """Copy what tells how it went, and nothing of the release, since anyone can download it."""
    for path in (path for pattern in KEPT for path in work.rglob(pattern)):
        if "releases" in path.relative_to(work).parts:
            continue
        kept = out / path.relative_to(work)
        kept.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, kept)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("release", type=Path)
    parser.add_argument("work", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--whole", action="store_true", help="run the launcher's cases and the test save too")
    arguments = parser.parse_args()
    release, work, out = (path.resolve() for path in (arguments.release, arguments.work, arguments.out))
    work.mkdir()
    out.mkdir()

    new = Packed({path.name: path for path in release.iterdir()})
    launcher = new.program("launcher", work)

    def save_run() -> None:
        data = play_save(new, ROOT, work / "save-run")
        logs = out / "save-run"
        logs.mkdir()
        for path in (*data.glob("m*.txt"), data / "run.log"):
            shutil.copy(path, logs)

    steps: dict[str, Callable[[], None]] = {
        "its version": lambda: check_core(launcher, new.facts["core"]),
        "its icon": lambda: check_icon(launcher, work),
        "a first install, hosting and joining": lambda: check_first_install(new, work / "first-install"),
    }
    if arguments.whole:
        steps |= {"the test save": save_run, "every case of the launcher": lambda: check_cases(release, work)}
    failed = []
    for name, step in steps.items():
        print(f"== {name}", flush=True)
        # One failure says nothing about the next step, and a run takes long to start.
        try:
            step()
        except Failed as failure:
            failed.append(f"{name}: expected {failure}")
        except Exception:
            failed.append(f"{name}: {traceback.format_exc()}")
    keep(work, out)
    print("\n".join(f"FAIL {line}" for line in failed) or "all ok")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
