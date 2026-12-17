"""What the checks ask of the system, on Linux here and on GitHub's Windows."""

import os
import signal
import subprocess
import sys
from pathlib import Path

WINDOWS = sys.platform == "win32"
OS = "windows" if WINDOWS else "linux"
SUFFIX = ".exe" if WINDOWS else ""
GAME = f"openttd{SUFFIX}"
# Where programs put a user's own files, the launcher's among them.
FILES_VARIABLE = "LOCALAPPDATA" if WINDOWS else "XDG_DATA_HOME"


def descendants(process: int, since: float) -> dict[int, str]:
    """The name of each process that this one or one of those started, also after it ended itself. For Windows.

    Args:
        process: The number of the first one.
        since: When it started. An older process can have a parent that ended and whose number this one got.
    """
    import psutil  # ty: ignore[unresolved-import]

    running = (one.info for one in psutil.process_iter(["pid", "ppid", "name", "create_time"]))
    # Windows stamps a start with a coarser clock, some hundredths of a second behind.
    listed = [one for one in running if (one["create_time"] or 0) > since - 1]
    family, found = {process}, {}
    while grown := {one["pid"]: one["name"] for one in listed if one["ppid"] in family and one["pid"] not in family}:
        family |= grown.keys()
        found |= grown
    return found


def games_of(process: int, since: float) -> list[int]:
    if WINDOWS:
        # A launcher that replaced itself is another process there.
        return [pid for pid, name in descendants(process, since).items() if name == GAME]
    listed = subprocess.run(["pgrep", "-P", str(process)], capture_output=True, text=True, timeout=10)
    return [int(pid) for pid in listed.stdout.split()]


def is_running(process: int) -> bool:
    if WINDOWS:
        import psutil  # ty: ignore[unresolved-import]

        return psutil.pid_exists(process)
    return Path(f"/proc/{process}").exists()


def kill(process: int) -> None:
    # Windows ends a process at once on either, and has only this one.
    os.kill(process, signal.SIGTERM if WINDOWS else signal.SIGKILL)


def compile_program(source: str, program: Path) -> Path:
    """Make a stand-in program, since Windows starts no script in its place."""
    text = program.with_suffix(".rs")
    text.write_text(source)
    subprocess.run(["rustc", "-o", program, text], check=True, timeout=120)
    return program
