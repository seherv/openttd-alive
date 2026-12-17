#!/usr/bin/env python3
"""Sums the call stacks of a perf recording by function, since perf report splits one function over several rows.

Reads `perf script -F comm,ip,sym` text. Shares are of all samples, or of the samples under --under.
"""

import argparse
import re
import sys
from collections import Counter
from pathlib import Path

FRAME = re.compile(r"^\s+[0-9a-f]+\s+(.*)$")


def drop_arguments(symbol: str) -> str:
    """Drops the argument list at the end of a symbol, keeping the parens inside its name, as in operator() or a lambda's."""
    text = symbol.removesuffix(" const")
    if not text.endswith(")"):
        return symbol
    depth = 0
    for index in range(len(text) - 1, 0, -1):
        if text[index] == ")":
            depth += 1
        elif text[index] == "(":
            depth -= 1
            if depth == 0:
                return text[:index]
    return symbol


def short_name(symbol: str, width: int) -> str:
    """Drops a symbol's argument list and cuts it to the column width."""
    name = drop_arguments(symbol)
    return name if len(name) <= width else name[: width - 1] + "~"


def read_stacks(path: Path) -> list[tuple[str, list[str]]]:
    """Returns each sample as its thread name and its frames, innermost first."""
    stacks: list[tuple[str, list[str]]] = []
    thread = ""
    frames: list[str] = []
    with path.open(errors="replace") as text:
        for line in text:
            frame = FRAME.match(line)
            if frame:
                frames.append(frame.group(1).strip())
                continue
            if line.strip():
                thread = line.strip()
                continue
            if frames:
                stacks.append((thread, frames))
            frames = []
    if frames:
        stacks.append((thread, frames))
    return stacks


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("script", type=Path, help="output of perf script -F comm,ip,sym")
    parser.add_argument("--under", help="count only samples with a frame whose name contains this, and only the frames below it")
    parser.add_argument("--callers", help="list the direct callers of frames whose name contains this")
    parser.add_argument("--top", type=int, default=40)
    parser.add_argument("--width", type=int, default=90)
    parser.add_argument("--min", type=float, default=0.2, help="smallest inclusive share to print, in percent")
    args = parser.parse_args()

    stacks = read_stacks(args.script)
    total_all = len(stacks)
    inclusive: Counter[str] = Counter()
    self_time: Counter[str] = Counter()
    callers: Counter[str] = Counter()
    total = 0
    for _thread, frames in stacks:
        if args.callers:
            hits = [depth for depth, name in enumerate(frames) if args.callers in name]
            if not hits:
                continue
            total += 1
            outer = hits[-1]
            callers[frames[outer + 1] if outer + 1 < len(frames) else "(top)"] += 1
            continue
        if args.under:
            roots = [depth for depth, name in enumerate(frames) if args.under in name]
            if not roots:
                continue
            frames = frames[: roots[-1] + 1]
        total += 1
        self_time[frames[0]] += 1
        for name in set(frames):
            inclusive[name] += 1

    if total == 0:
        sys.exit("no sample matches")
    print(f"{total} samples, {100 * total / total_all:.2f}% of {total_all}")
    if args.callers:
        for name, count in callers.most_common(args.top):
            print(f"{100 * count / total:6.2f}%  {short_name(name, args.width)}")
        return
    print(" incl%  self%  function")
    for name, count in inclusive.most_common():
        share = 100 * count / total
        if share < args.min:
            break
        print(f"{share:6.2f} {100 * self_time[name] / total:6.2f}  {short_name(name, args.width)}")
        args.top -= 1
        if args.top == 0:
            break


if __name__ == "__main__":
    main()
