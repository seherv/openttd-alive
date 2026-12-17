"""Writes the convoys scene's test copy of the ship set's NML: the hovercraft gets a 3-hold badge, the Europa barge a 1-hold one.

Both are inputs chosen to break the hold badge (docs/ship-holds-code.md). Run as
`python3 convoy_set.py <shipset/build/peeps_ships.nml> <out.nml>`, then nmlc from shipset/.
"""

import argparse
import re
from pathlib import Path

ADDED = {"pegwell_super_4_hovercraft": "peeps_ship_holds/3", "europa_barge": "peeps_ship_holds/1"}


def patched(nml: str) -> str:
    table = re.search(r"badgetable \{([^}]*)\}", nml)
    assert table is not None, "no badgetable"
    labels = ", ".join(f'"{label}"' for label in ADDED.values() if f'"{label}"' not in table[1])
    if labels:
        nml = nml.replace(table[0], f"badgetable {{{table[1].rstrip()}, {labels} }}", 1)
    for item, label in ADDED.items():
        start = nml.index(f"item(FEAT_SHIPS, {item},")
        badges = nml.index("badges: [", start)
        nml = nml[: badges + len("badges: [")] + f'"{label}", ' + nml[badges + len("badges: [") :]
    return nml


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("nml", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    args.out.write_text(patched(args.nml.read_text()))


if __name__ == "__main__":
    main()
