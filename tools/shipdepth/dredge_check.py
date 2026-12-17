"""Checks a shipdepth dredge run (run.sh <dir> <months> dredge, lanes in dredge_steps.sh).

Prints what each lane, the money and the reload did, then FAIL lines, and exits 1 on any failure. Run as
`python3 dredge_check.py <work dir>`.
"""

import argparse
import re
import sys
from pathlib import Path

LANE_A, LANE_B, LANE_C, CANAL = "135_62", "118_80", "118_82", "160_33"
LANE_A_TILES, LANE_B_TILES, LANE_C_TILES = 4, 14, 4
# The ring dug under cap_dig in month 3 (dredge_steps.sh), 13 by 7 tiles.
RING_TILES = 13 * 7
DUG = 90
SHALLOW = 70
# The capped freighter that loads at the 9 m quay, behind lane A, and the one that waits capped while its ring is dug.
CAPPED = "cap_deep"
WAITING = "cap_dig"
REFUSALS = ("no open sea, canal or river", "shallower than that", "generic", "generic", "owned by")


def depths(text: str, lane: str, nth: int = -1) -> list[str]:
    """The depths of a lane's tiles in its nth depth line of a log, as logged, - off plain water."""
    lines = re.findall(rf"dredge,depth,{lane},\w+,([\d -]+)", text)
    return lines[nth].split() if lines else []


def companies(text: str, number: str) -> list[dict[str, int]]:
    """Every info line of a company in a log, in order."""
    found = re.findall(rf"dredge,company,{number},money (-?\d+),construction (-?\d+),limit (\d+),ships need (\d+)", text)
    return [dict(zip(("money", "construction", "limit", "need"), map(int, groups))) for groups in found]


def digs(text: str) -> list[tuple[str, str]]:
    """Each dig a log made: ok with its estimate and cost, or error with its reason."""
    return re.findall(r"dredge,dig,(ok,estimate -?\d+,cost -?\d+|error,.*)", text)


def unchanged(fails: list[str], name: str, text: str, number: str = "1") -> None:
    """A refused step charged nothing: the company's money and construction spending are the same after it."""
    lines = companies(text, number)
    if len(lines) < 2 or lines[0]["money"] != lines[-1]["money"] or lines[0]["construction"] != lines[-1]["construction"]:
        fails.append(f"{name}: a refusal changed the money ({lines})")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("work", type=Path)
    args = parser.parse_args()
    work = args.work
    months = sorted(work.glob("m*.txt"), key=lambda p: int(p.stem[1:]))
    text = {p.stem: p.read_text(errors="replace") for p in [*months, *work.glob("d*.txt"), *work.glob("r*.txt")]}
    log = (work / "run.log").read_text(errors="replace")
    fails: list[str] = []
    if len(months) < 12:
        print(f"FAIL only {len(months)} months logged")
        return 1
    last = months[-1].stem
    fails += [f"{name}: {line}" for name, body in text.items() for line in body.splitlines() if "mismatch" in line.lower()]

    refusals = digs(text.get("d2", ""))
    print(f"refusals: {refusals}")
    if len(refusals) != len(REFUSALS) or any(not (r.startswith("error,") and want in r) for r, want in zip(refusals, REFUSALS)):
        fails.append(f"the refusals are not {REFUSALS}")
    unchanged(fails, "d2", text.get("d2", ""))
    unchanged(fails, "d2", text.get("d2", ""), "2")
    if depths(text.get("d2", ""), LANE_A) != [str(SHALLOW)] * LANE_A_TILES:
        fails.append("a refusal dug lane A")
    canal_before = depths(text.get("m1", ""), CANAL)
    canal_after = depths(text.get("d2", ""), CANAL)
    print(f"canal before {canal_before}, after its refusal {canal_after}")
    if not canal_before or canal_before != canal_after:
        fails.append("the other company's canal changed or is missing")

    prices = dict(re.findall(r"dredge,price,(\d+),tiles \d+,price (-?\d+)", text.get("d3", "")))
    lane_a = digs(text.get("d3", ""))
    before, after = (companies(text.get("d3", ""), "1") + [{}, {}])[:2]
    print(f"lane A: list price at 9 m {prices.get(str(DUG))}, dig {lane_a}, money {before.get('money')} then {after.get('money')}")
    match = re.fullmatch(r"ok,estimate (-?\d+),cost (-?\d+)", lane_a[0]) if lane_a else None
    if match is None:
        fails.append("lane A was not dug")
        price = 0
    else:
        price = int(match[2])
        if match[1] != match[2] or prices.get(str(DUG)) != match[2]:
            fails.append("lane A's estimate, list price and charge differ")
        if before.get("money", 0) - after.get("money", 0) != price:
            fails.append("lane A took other money than its price")
        if before.get("limit", 0) - after.get("limit", 0) != LANE_A_TILES:
            fails.append("lane A did not count its tiles against the terraform limit")
    if depths(text.get("d3", ""), LANE_A) != [str(DUG)] * LANE_A_TILES:
        fails.append("lane A was not at its target at once")
    per_tile = price // LANE_A_TILES
    if price != per_tile * LANE_A_TILES or per_tile <= 0:
        fails.append(f"lane A's price {price} is no whole tile price")

    lane_b = digs(text.get("d6", ""))
    print(f"lane B at the terraform limit: {lane_b}")
    if not lane_b or "limit reached" not in lane_b[0].lower():
        fails.append("lane B was not refused by the terraform limit")
    unchanged(fails, "d6", text.get("d6", ""))
    if depths(text.get("d6", ""), LANE_B) != [str(SHALLOW)] * LANE_B_TILES:
        fails.append("the terraform limit refusal dug lane B")

    lane_c_broke = digs(text.get("d7", ""))
    lane_c = digs(text.get("d9", ""))
    print(f"lane C with no money {lane_c_broke}, with money {lane_c}")
    if not lane_c_broke or "not enough cash" not in lane_c_broke[0].lower():
        fails.append("lane C was not refused for money")
    unchanged(fails, "d7", text.get("d7", ""))
    if depths(text.get("d7", ""), LANE_C) != [str(SHALLOW)] * LANE_C_TILES:
        fails.append("lane C was dug with no money")
    if not lane_c or not lane_c[0].startswith(f"ok,estimate {per_tile * LANE_C_TILES},cost {per_tile * LANE_C_TILES}"):
        fails.append(f"lane C was not dug at {per_tile} a tile once the money came")
    if depths(text[last], LANE_C) != [str(DUG)] * LANE_C_TILES:
        fails.append("lane C is not at its target at the end")

    spent = companies(text[last], "1")[-1]["construction"] - companies(text["m2"], "1")[-1]["construction"]
    dug_tiles = LANE_A_TILES + LANE_C_TILES + RING_TILES
    print(f"spent {spent} on {dug_tiles} tiles, {per_tile} a tile")
    if spent != per_tile * dug_tiles:
        fails.append(f"construction spending {spent} is not the two lanes' and the ring's price")
    unit = re.search(rf"SHIPDEPTH ship {WAITING} \d+ unit (\d+)", log)
    ring = text.get("ring", "")
    ring_digs = digs(ring)
    caps = re.findall(rf"shipdepth,ship,{unit[1] if unit else -1},[^,]*,[^,]*,cap ([\d.]+) m,load (\d+)/(\d+),order (\d+)", ring)
    waiting_loads = [(int(a), int(b)) for a, b in re.findall(rf"SHIPDEPTH load {WAITING} \d+ (\d+)/(\d+)", log)]
    filled = any(load == capacity > 0 for load, capacity in waiting_loads)
    print(f"{WAITING}: ring dig {ring_digs}, cap and load around it {caps}, loads {waiting_loads}")
    if not ring_digs or not ring_digs[0].startswith("ok,"):
        fails.append("the ring under the waiting freighter was not dug")
    if len(caps) != 2 or caps[0][0] != "7.0" or caps[0][3] != "3" or int(caps[0][1]) == 0:
        fails.append(f"{WAITING} was not loading capped at 7 m with some wood when its ring was dug")
    if not filled:
        fails.append(f"{WAITING} never filled after its ring was dug")

    capped_before = [re.search(r"shipdepth,ship,\d+,draft 7.0/4.0 m,[^,]*,cap ([\d.]+) m", text[m.stem]) for m in months if int(m.stem[1:]) <= 2]
    # The ring caps every load before lane A, so a full load comes after it.
    loads = [(int(a), int(b)) for a, b in re.findall(rf"SHIPDEPTH load {CAPPED} \d+ (\d+)/(\d+)", log)]
    full = any(load == capacity > 0 for load, capacity in loads)
    print(f"{CAPPED}: caps before the lane {[c[1] for c in capped_before if c]}, loaded full after {full}")
    if not any(c and c[1] == "7.0" for c in capped_before):
        fails.append("no freighter was capped at 7 m before the lane")
    if not full:
        fails.append(f"{CAPPED} never loaded full after the lane")

    if "r1" not in text:
        fails.append("the reload never reached its first month")
    else:
        reload_lane = depths(text["r0"], LANE_A)
        print(f"reload: lane A {reload_lane}")
        if reload_lane != [str(DUG)] * LANE_A_TILES:
            fails.append("the reload lost lane A's depth")
    for fail in fails:
        print(f"FAIL {fail}")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
