"""Checks and compares the month logs (m<N>.txt) the headless game tests write.

check: every month logged, peeps_check and peeps_farm check ok each month, the game exited cleanly, left no crash files and loaded each AI as saved.
With --reload-exit, the end save loaded again too, with both checks ok.
compare same: two runs from one save, month by month, every line but wall time and memory must match.
compare sync: a server and a client that joined it, matched by date. The client must log the server's first month,
and every month after the first must match, counters included, since each month script resets them on both sides.
"""

import argparse
import re
import sys
from difflib import unified_diff
from pathlib import Path

CHECK_LINES = ("Peep ledger ok", "Peep homes ok", "Industry rings ok", "farm,check,ok")
# Exact crash handler and runtime strings, since a dedicated server's run.log also holds peeps_info lines like "0 crashed".
CRASH = re.compile(r"Crash encountered|Assertion failed|assertion failed|Segmentation fault|terminate called|Aborted \(core")
CRASH_FILES = ("crash*.log", "crash*.sav", "crash*.dmp")
# A save's AI that failed to load as saved: missing, so any AI found runs in its place (the stock ones in content_download
# included), a newer version without its save data, or PeepsAI on a build without ScriptLine.
RANDOM_AI = re.compile(r"which is no longer available|the index 'AILine")
DESYNC = re.compile(r"desync|sync error|out of sync", re.IGNORECASE)
NEVER_COMPARED = re.compile(r"^\s*(cost:|memory:)|Console log")
# The server lists the client's company password state, the client does not.
PROTECTION = re.compile(r"\s+(un)?protected\s*$")
# The rides and walks counted in the commute pass under way, which a client that joined during it saw only part of.
PASS_COUNTS = re.compile(r"^(\s*commutes: ).*?(, over .*)$")


def month_files(run: Path) -> dict[int, Path]:
    found = {}
    for path in run.glob("m*.txt"):
        number = re.fullmatch(r"m(\d+)\.txt", path.name)
        if number:
            found[int(number.group(1))] = path
    return found


def game_log_problems(game_log: Path) -> list[str]:
    if not game_log.exists():
        return []
    lines = game_log.read_text(errors="replace").splitlines()
    crashes = [line for line in lines if CRASH.search(line)]
    problems = [f"{game_log.name}: {line[:160]}" for line in crashes[:3]]
    if any(RANDOM_AI.search(line) for line in lines):
        problems.append(f"{game_log.name}: a save's AI did not load as saved (ai_fallback in testlib.sh)")
    return problems


def reload_problems(run: Path, reload_exit: int) -> list[str]:
    """The end save loaded again by play_test.sh, which logs reload.txt only when the load works."""
    game_log = run / "reload.log"
    problems = game_log_problems(game_log)
    if reload_exit != 0:
        problems.append(f"reload: game exit status {reload_exit}")
    reload_log = run / "reload.txt"
    if not reload_log.exists():
        game_lines = game_log.read_text(errors="replace").splitlines() if game_log.exists() else []
        reason = next((line.strip()[:160] for line in game_lines if "Game load failed" in line), "")
        problems.append(f"reload: save/end.sav did not load, see {game_log}")
        if reason:
            problems.append(f"    {reason}")
        return problems
    text = reload_log.read_text(errors="replace")
    broken = [line for line in CHECK_LINES if line not in text]
    if broken:
        problems.append(f"reload: {', '.join(broken)} missing")
    return problems


def check(run: Path, months: int, exit_status: int, reload_exit: int | None) -> list[str]:
    problems = []
    logs = month_files(run)
    missing = [i for i in range(1, months + 1) if i not in logs]
    if missing:
        problems.append(f"months not logged: {missing}")
    for i, path in sorted(logs.items()):
        text = path.read_text(errors="replace")
        broken = [line for line in CHECK_LINES if line not in text]
        if broken:
            problems.append(f"m{i}: {', '.join(broken)} missing")
        failed = [line for line in text.splitlines() if "BROKEN" in line]
        problems.extend(f"m{i}: {line[:200]}" for line in failed[:3])
    if exit_status != 0:
        problems.append(f"game exit status {exit_status}")
    problems.extend(game_log_problems(run / "run.log"))
    if reload_exit is not None:
        problems.extend(reload_problems(run, reload_exit))
    for pattern in CRASH_FILES:
        problems.extend(f"crash file {path.name}" for path in run.glob(pattern))
    return problems


def kept_lines(path: Path, mode: str) -> list[str]:
    kept = []
    for line in path.read_text(errors="replace").splitlines():
        if NEVER_COMPARED.search(line):
            continue
        if mode == "sync":
            line = PROTECTION.sub("", line.rstrip())
            line = PASS_COUNTS.sub(r"\1...\2", line)
        kept.append(line)
    return kept


def date_of(path: Path) -> str | None:
    found = re.search(r"^Date: (.+)$", path.read_text(errors="replace"), re.MULTILINE)
    return found.group(1) if found else None


def month_pairs(left: Path, right: Path, mode: str, months: int) -> tuple[list[tuple[str, Path, Path]], list[str]]:
    left_logs = month_files(left)
    right_logs = month_files(right)
    wanted = range(1, months + 1)
    if mode == "same":
        missing = [i for i in wanted if i not in left_logs or i not in right_logs]
        pairs = [(f"m{i}", left_logs[i], right_logs[i]) for i in wanted if i not in missing]
        return pairs, [f"months not logged by both runs: {missing}"] if missing else []
    problems = []
    if 1 in left_logs and 1 in right_logs and date_of(left_logs[1]) != date_of(right_logs[1]):
        problems.append(f"the client joined late: its first month is {date_of(right_logs[1])}, the server's {date_of(left_logs[1])}")
    right_by_date = {date_of(path): path for path in right_logs.values() if date_of(path)}
    pairs = []
    for i in wanted:
        date = date_of(left_logs[i]) if i in left_logs else None
        if date is None or date not in right_by_date:
            problems.append(f"server m{i} ({date}) has no client month to compare")
            continue
        pairs.append((date, left_logs[i], right_by_date[date]))
    return pairs, problems


def compare(left: Path, right: Path, mode: str, months: int) -> list[str]:
    pairs, problems = month_pairs(left, right, mode, months)
    for index, (label, left_path, right_path) in enumerate(pairs):
        # The join month's counters started at the join on the client, at the last reset on the server.
        if mode == "sync" and index == 0:
            continue
        diff = list(unified_diff(kept_lines(left_path, mode), kept_lines(right_path, mode), n=0, lineterm=""))
        changed = [line for line in diff[2:] if line[:1] in "+-"]
        if changed:
            problems.append(f"{label}: {len(changed)} lines differ")
            problems.extend(f"    {line[:200]}" for line in changed[:6])
    if mode == "sync":
        for side in (left, right):
            run_log = side / "run.log"
            text = run_log.read_text(errors="replace") if run_log.exists() else ""
            hits = [line for line in text.splitlines() if DESYNC.search(line) and "Missed frame" not in line]
            problems.extend(f"{side.name} run.log: {line[:160]}" for line in hits[:3])
    print(f"compared {len(pairs)} months ({mode})")
    return problems


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    check_parser = commands.add_parser("check")
    check_parser.add_argument("run", type=Path)
    check_parser.add_argument("months", type=int)
    check_parser.add_argument("--exit", type=int, default=0, dest="exit_status")
    check_parser.add_argument("--reload-exit", type=int, default=None, dest="reload_exit")
    compare_parser = commands.add_parser("compare")
    compare_parser.add_argument("mode", choices=("same", "sync"))
    compare_parser.add_argument("left", type=Path)
    compare_parser.add_argument("right", type=Path)
    compare_parser.add_argument("months", type=int)
    args = parser.parse_args()

    if args.command == "check":
        problems = check(args.run, args.months, args.exit_status, args.reload_exit)
        verdict = f"{args.run.name}: {args.months} months, checks ok"
    else:
        problems = compare(args.left, args.right, args.mode, args.months)
        verdict = f"{args.left.name} and {args.right.name} match"
    if problems:
        print(f"FAIL {args.command} {args.run.name if args.command == 'check' else args.mode}")
        print("\n".join(problems))
        sys.exit(1)
    print(f"ok {verdict}")


if __name__ == "__main__":
    main()
