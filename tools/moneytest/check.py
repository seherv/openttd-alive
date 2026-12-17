# /// script
# requires-python = ">=3.12"
# dependencies = ["pillow"]
# ///
"""Judge a money test run (run.sh) against the money table in DESIGN.md Money, at medium costs, and the sets' figures.

Usage: uv run check.py <work dir>. Fails on start money, an infrastructure price or cargo income off the table, a trial
vehicle whose price or running is more than half a factor step off figures.py, a rail station built or joined at another
cost than the platform price gives, a bridge look missing, priced off the table or with a speed limit, a bridge length
offered the wrong looks, a bridge or tunnel whose cost a tile differs from the table's or grows with length, a road
trial or train line whose build or vehicles stray from the table's and figures.py's, a timed vehicle that never made a
round trip, found its far stop empty or lacks a fuel line in its last report's month log, or transfer credits that miss
the feeder share of the computed pay.
Prints each trial's total, whether both fit under the loan ceiling, and each timed vehicle's year of pay against its
running and fuel. A run must end within its first year, since profit this year resets.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "trainset" / "tools"))

import trains  # noqa: E402

import figures  # noqa: E402  trains puts tools/vehiclesets on the path
import road_vehicles as road  # noqa: E402

PRICES = {
    "road piece": 50,
    "road depot": 2000,
    "bus stop": 500,
    "truck stop": 500,
    "rail track": 150,
    "signal": 100,
    "rail depot": 3000,
    "station tile": 500,
}
DAY_LENGTH = 28
TRUCK = "Box truck"
LOCO = "DB 261 'Gravita 10BB' (Diesel)"
WAGON = "Hopper wagon"
TRAINS = {train.name: train for train in trains.roster()}
# Each trial vehicle's price and set running, without the fuel the game charges by distance, and their factor steps in
# pounds: running a calendar year at day length 28.
TRIAL_VEHICLES = {
    TRUCK: (figures.priced("road", figures.BOX_TRUCK).price, figures.set_running("road", figures.BOX_TRUCK),
        road.PRICE_STEP, road.RUNNING_STEP),
    **{
        name: (figures.priced("rail", figure).price, figures.set_running("rail", figure),
            trains.price_step(TRAINS[name].price_base), trains.in_game(TRAINS[name].running_base, 1) * trains.RUNNING_YEAR)
        for name, figure in ((LOCO, figures.GRAVITA), (WAGON, figures.HOPPER))
    },
}
TRUCKS = 4
LINE_TRAINS = 2
INCOME = {"PASS": 4.17, "MAIL": 3, "COAL": 10, "OIL_": 10, "GOOD": 4, "CLTH": 4, "MEDS": 6, "BRED": 2, "PETR": 2, "FICR": 20}
# The trials without their vehicles: 60 tiles of road, 4 stops and a depot at £10,000, and 150 tiles of track, three 2
# by 4 stations, 10 signals and a depot at £47,500, each plus the clearing its site needs.
ROAD_BUILD = (10000, 13000)
TRAIN_BUILD = (47500, 56000)
BRIDGE_TILE = 300
# An unlimited bridge reads as the largest speed a bridge holds.
NO_SPEED_LIMIT = 65535
# The bridge type IDs that span each length, heads included (`_orig_bridge` in table/bridge_land.h).
BRIDGE_FITS = {
    "head_to_head": {0, 1, 2, 9},
    "short": {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12},
    "beam_end": {0, 1, 3, 4, 5, 6, 7, 8, 10, 11, 12},
    "beam_past": {0, 3, 4, 5, 6, 7, 8, 10, 11, 12},
    "long": {0, 3, 4, 5, 10, 11, 12},
}
BRIDGE_TYPES = set(range(13))
# A tile built on grass or rough land also pays the base game's clearing, at most this much.
CLEAR_MOST = 40
# A bridge or tunnel tile with its rail: £300 and a £150 rail tile. The two lengths' difference leaves out the ends.
TUNNELBRIDGE_TILE = 300 + 150


def ai_lines(work: Path) -> list[str]:
    log = (work / "run.log").read_text(errors="replace")
    return [line.split("MONEYTEST ", 1)[1] for line in log.splitlines() if "MONEYTEST " in line]


def number_after(line: str, key: str) -> int:
    match = re.search(rf"{re.escape(key)} (-?\d+)", line)
    if match is None:
        raise ValueError(f"no {key!r} in: {line}")
    return int(match.group(1))


def fuel_cost(work: Path, report: str) -> float | None:
    """The reported vehicle's fuel this year, from the month log of the report's date, since fuel comes off profit."""
    match = re.search(r" id (\d+) date (\d{4}-\d{2}-\d{2})", report)
    if match is None:
        return None
    vehicle, date = match.groups()
    for log in work.glob("m*.txt"):
        text = log.read_text(errors="replace")
        if f"Date: {date}\n" not in text:
            continue
        match = re.search(rf"^fuel,{vehicle},.*?,cost (\d+\.\d+),", text, re.MULTILINE)
        return float(match.group(1)) if match else None
    return None


def near(value: int, want: int, slack: float = 0.01) -> bool:
    return abs(value - want) <= max(1, want * slack)


def check(work: Path) -> list[str]:
    lines = ai_lines(work)
    failures: list[str] = []

    money = next(line for line in lines if line.startswith("money "))
    for key, want in {"cash": 250000, "loan": 250000, "max loan": 550000, "interest": 2}.items():
        if number_after(money, key) != want:
            failures.append(f"{key} {number_after(money, key)}, table {want}")

    price_lines = [line for line in lines if line.startswith("price ")]
    for key, want in PRICES.items():
        line = next(line for line in price_lines if f"{key} " in line)
        if not near(number_after(line, key), want):
            failures.append(f"{key} costs {number_after(line, key)}, table {want}")

    bridges = [line for line in lines if line.startswith("bridge ") and " max length " in line]
    bridge_types = {number_after(bridge, "type") for bridge in bridges}
    if bridge_types != BRIDGE_TYPES:
        failures.append(f"buildable bridge types {sorted(bridge_types)}, want {sorted(BRIDGE_TYPES)}")
    for bridge in bridges:
        name = bridge.removeprefix("bridge ").split(" max length")[0]
        if number_after(bridge, "speed") != NO_SPEED_LIMIT:
            failures.append(f"{name} has a speed limit: {bridge}")
        for length in (3, 10):
            cost = number_after(bridge, f"length {length}")
            if not near(cost, BRIDGE_TILE * length):
                failures.append(f"{name} of {length} tiles costs {cost}, table {BRIDGE_TILE * length}")
    for case, want in BRIDGE_FITS.items():
        prefix = f"bridge fits {case} types"
        fits = next((line for line in lines if line.startswith(prefix)), None)
        if fits is None:
            failures.append(f"no bridge fits line for {case}")
        elif (types := {int(word) for word in fits.removeprefix(prefix).split()}) != want:
            failures.append(f"{case} fits bridge types {sorted(types)}, want {sorted(want)}")

    built_price: dict[str, int] = {}
    for name, (price, running, price_step, running_step) in TRIAL_VEHICLES.items():
        line = next((line for line in lines if line.startswith(f"engine {name} |")), None)
        if line is None:
            failures.append(f"{name} is not sold")
            continue
        built_price[name] = number_after(line, "price")
        if abs(built_price[name] - price) > price_step / 2 + 1:
            failures.append(f"{name} costs {built_price[name]}, figures.py {price:.0f}")
        # The AI reads running in whole pounds a year of 365 days, so its figure can miss by a day length's pounds more.
        running_year = number_after(line, "running") * DAY_LENGTH
        if abs(running_year - running) > running_step / 2 + DAY_LENGTH:
            failures.append(f"{name} runs {running_year} a year, figures.py {running:.0f}")

    for kind in ("bridge", "tunnel"):
        short = next((line for line in lines if line.startswith(f"{kind} case short ")), None)
        long = next((line for line in lines if line.startswith(f"{kind} case long ")), None)
        if short is None or long is None or " built true " not in short or " built true " not in long:
            failures.append(f"{kind}: {short} / {long}")
            continue
        extra_tiles = number_after(long, "tiles") - number_after(short, "tiles")
        step = number_after(long, "cost") - number_after(short, "cost")
        if abs(step - extra_tiles * TUNNELBRIDGE_TILE) > 2 * CLEAR_MOST:
            failures.append(f"{kind} {extra_tiles} tiles longer costs {step} more, table {extra_tiles * TUNNELBRIDGE_TILE}")

    for label, pounds in INCOME.items():
        line = next(line for line in lines if line.startswith(f"cargo {label} "))
        pence = round(pounds * 100)
        if number_after(line, "30 tiles") != pence:
            failures.append(f"{label} pays {number_after(line, '30 tiles')} pence a unit over 30 tiles, table {pence}")

    road = next(line for line in lines if line.startswith("road trial built"))
    train = next(line for line in lines if line.startswith("train line built"))
    road_total = number_after(road, "total")
    train_total = number_after(train, "total")
    trucks = number_after(road, "trucks")
    line_trains = number_after(train, "trains")
    if "built true" not in road or not ROAD_BUILD[0] <= road_total - trucks <= ROAD_BUILD[1]:
        failures.append(f"road trial: {road}")
    if "built true" not in train or not TRAIN_BUILD[0] <= number_after(train, "line") <= TRAIN_BUILD[1]:
        failures.append(f"train line: {train}")
    if set(built_price) == set(TRIAL_VEHICLES):
        if trucks != TRUCKS * built_price[TRUCK]:
            failures.append(f"{TRUCKS} trucks cost {trucks}, the purchase list {TRUCKS * built_price[TRUCK]}")
        train_price = built_price[LOCO] + figures.GRAVITA.cars * built_price[WAGON]
        if line_trains != LINE_TRAINS * train_price:
            failures.append(f"{LINE_TRAINS} trains cost {line_trains}, the purchase list {LINE_TRAINS * train_price}")

    cases = [line for line in lines if line.startswith("station case ")]
    if len(cases) != 10:
        failures.append(f"{len(cases)} station cases of 10")
    for line in cases:
        clearing = number_after(line, "cost") - number_after(line, "table")
        if " built true " not in line or not 0 <= clearing <= CLEAR_MOST * number_after(line, "tiles"):
            failures.append(line)

    reports: dict[str, list[str]] = {}
    for line in lines:
        if line.startswith("vehicle "):
            reports.setdefault(line.split()[1], []).append(line)
    share = number_after(next(line for line in lines if line.startswith("feeder share ")), "share") / 100
    max_loan = number_after(money, "max loan")
    fits = "fit" if road_total + train_total <= max_loan else "do not fit"
    print(f"road trial {road_total}, train line {train_total}, together {road_total + train_total}: they {fits} under the"
        f" {max_loan} loan ceiling")
    for name in [f"truck{n}" for n in range(TRUCKS)] + ["train"]:
        line = reports.get(name, [None])[-1]
        if line is None or number_after(line, "round trips") == 0:
            failures.append(f"{name} made no round trip: {line}")
            continue
        # The first report comes before the month scripts' first supply.
        if any(number_after(report, "waiting") == 0 for report in reports[name][1:]):
            failures.append(f"{name}'s far stop ran out, so its loads waited for supply")
        trips = number_after(line, "round trips")
        loads = number_after(line, "loads")
        load_pay = number_after(line, "load pays") / 100
        running_year = number_after(line, "running") * DAY_LENGTH
        fuel = fuel_cost(work, line)
        if fuel is None:
            failures.append(f"{name} has no fuel line in a month log dated as its last report: {line}")
            continue
        # No stop takes the load, so each one earns the feeder share of its pay as a transfer credit.
        running_so_far = running_year * number_after(line, "tick") / figures.YEAR_TICKS
        credited = number_after(line, "profit this year") + running_so_far + fuel
        if not 0.95 * share * trips * load_pay <= credited <= 1.05 * share * loads * load_pay:
            failures.append(f"{name} was credited {credited:.0f}, not {share:.0%} of {trips} to {loads} loads at {load_pay:.0f}")
        mean_ticks = number_after(line, "mean ticks")
        loads_a_year = figures.YEAR_TICKS / mean_ticks
        print(f"{name}: {trips} round trips of {mean_ticks} ticks, {loads_a_year:.0f} loads of"
            f" {number_after(line, 'capacity')} a year over {number_after(line, 'distance')} tiles paying"
            f" {loads_a_year * load_pay:,.0f} against {running_year:,} running and"
            f" {fuel * figures.YEAR_TICKS / number_after(line, 'tick'):,.0f} fuel")
    return failures


def main() -> None:
    work = Path(sys.argv[1])
    failures = check(work)
    for failure in failures:
        print(f"FAIL {failure}")
    print("money test: " + ("FAIL" if failures else "ok"))
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
