"""The licence texts of the Rust libraries inside the launcher and the server program."""

import json
import subprocess
from collections import defaultdict
from pathlib import Path

WORKSPACE = Path(__file__).resolve().parent
TARGETS = ("x86_64-unknown-linux-gnu", "x86_64-pc-windows-msvc")
# From the repos of crates that come without their text.
KEPT_TEXTS = WORKSPACE / "licences"
TEXTS = ("LICENSE", "LICENCE", "COPYING", "COPYRIGHT", "NOTICE", "UNLICENSE")


def crates_of(target: str) -> list[dict]:
    """The libraries built into the programs for one system. What only builds or tests them is left out."""
    command = ["cargo", "metadata", "--locked", "--quiet", "--format-version", "1", "--filter-platform", target]
    answer = subprocess.run(command, cwd=WORKSPACE, capture_output=True, text=True, check=True, timeout=300)
    metadata = json.loads(answer.stdout)
    nodes = {node["id"]: node for node in metadata["resolve"]["nodes"]}
    inside: set[str] = set()
    waiting = list(metadata["workspace_members"])
    while waiting:
        crate = waiting.pop()
        if crate in inside:
            continue
        inside.add(crate)
        used = (edge for edge in nodes[crate]["deps"] if any(kind["kind"] is None for kind in edge["dep_kinds"]))
        waiting.extend(edge["pkg"] for edge in used)
    return [crate for crate in metadata["packages"] if crate["id"] in inside and crate["source"]]


def crate_licences() -> str:
    """Every library, then each licence text once with the libraries that carry it.

    Raises:
        FileNotFoundError: A library has no text, here or in its package.
    """
    crates = {f"{crate['name']} {crate['version']}": crate for target in TARGETS for crate in crates_of(target)}
    carried: defaultdict[str, list[str]] = defaultdict(list)
    for name, crate in sorted(crates.items()):
        folder = Path(crate["manifest_path"]).parent
        texts = [path for path in sorted(folder.iterdir()) if path.is_file() and path.name.upper().startswith(TEXTS)]
        for path in texts or [KEPT_TEXTS / f"{crate['name']}.txt"]:
            carried[path.read_text(errors="replace").strip()].append(name)
    listed = [f"{name}, {crate['license'] or 'see below'}, {crate['repository'] or ''}" for name, crate in sorted(crates.items())]
    texts = [f"{'=' * 80}\n{', '.join(names)}\n{'=' * 80}\n\n{text}\n" for text, names in carried.items()]
    head = "The launcher and the server program hold these libraries. The licence texts follow the list.\n"
    return "\n".join([head, *listed, "", *texts])


if __name__ == "__main__":
    print(crate_licences())
