"""Judge the rows about where a car stands from the logs `park_rows.sh` left.

Rows k are those of docs/design/kerb-cars.md, rows t those of docs/design/tall-blocks.md. Reads the car trace and the
counts of each town and car park, and prints a line a row. Ends with 1 when a row fails.

  python3 tools/cars/park_rows.py <work dir>
"""

import re
import sys
from collections.abc import Iterable
from dataclasses import dataclass
from pathlib import Path

from rows import CLINIC, SHOP, CarEvent, Run, Verdict, tile

PARKED = ("parked", "parked in a bay")
HOUR_TICKS = 1800
BAY_WAIT_TICKS = 4 * HOUR_TICKS
HOUSE_BAYS = 120
SPOT_TILES = 4
TALL_TOWN = 0
LOT_TOWN = 1
HOUSES_BUILT = 40000

SPOTS = re.compile(r"carspots,(\d+),[^,]*,cars (\d+),at a kerb (\d+),on a lot (\d+),closed (\d+),in a bay (\d+),out (\d+)")
BAYS = re.compile(r"parkbays,(\d+),([^,]+),town (\d+),bays (\d+),held (\d+),standing (\d+),(.*)")
TILE = re.compile(r"parktile,([^,]+),.*,mouths(.*)")


@dataclass(frozen=True)
class TownCars:
    town: int
    cars: int
    kerbs: int
    lots: int
    closed: int
    bays: int
    out: int

    @property
    def undrawn(self) -> int:
        """Cars with no place, less those out."""
        return max(0, self.cars - self.kerbs - self.lots - self.bays - self.out)


@dataclass(frozen=True)
class ParkBays:
    tick: int
    tile: str
    town: int
    bays: int
    held: int


@dataclass(frozen=True)
class Count:
    """Every town's cars and every car park's bays at one tick."""

    tick: int
    towns: tuple[TownCars, ...]
    parks: tuple[ParkBays, ...]

    def town(self, town: int) -> TownCars:
        return next(cars for cars in self.towns if cars.town == town)


class ParkRun(Run):
    def __init__(self, folder: Path) -> None:
        super().__init__(folder)
        self.mouths_of: dict[str, set[str]] = {}
        self.counts = list(self.read_counts())
        self.mouths = {mouth for mouths in self.mouths_of.values() for mouth in mouths}
        self.standing = list(self.follow_cars())

    def read_counts(self) -> Iterable[Count]:
        """Each print of the towns with the car parks printed after it."""
        towns: list[TownCars] = []
        parks: list[ParkBays] = []
        for line in self.lines:
            if town := SPOTS.fullmatch(line):
                if parks:
                    yield Count(parks[0].tick, tuple(towns), tuple(parks))
                    towns, parks = [], []
                towns.append(TownCars(*map(int, town.groups())))
            elif park := BAYS.fullmatch(line):
                tick, park_tile, town_id, bays, held, _, _ = park.groups()
                parks.append(ParkBays(int(tick), park_tile, int(town_id), int(bays), int(held)))
            elif tile_line := TILE.fullmatch(line):
                park_tile, mouths = tile_line.groups()
                self.mouths_of[park_tile.replace("_", " ")] = {m.replace("_", " ") for m in mouths.split() if m != "none"}
        if parks:
            yield Count(parks[0].tick, tuple(towns), tuple(parks))

    def follow_cars(self) -> Iterable[tuple[CarEvent, list[CarEvent]]]:
        """Each set off with what the car did until the next one or its owner's home."""
        for events in self.by_peep.values():
            for index, event in enumerate(events):
                if event.what != "set off":
                    continue
                rest: list[CarEvent] = []
                for later in events[index + 1 :]:
                    if later.what == "set off":
                        break
                    rest.append(later)
                    if later.what == "put away":
                        break
                yield event, rest


def far(a: str, b: str) -> int:
    return max(abs(x - y) for x, y in zip(tile(a), tile(b)))


def first(rest: list[CarEvent], *names: str) -> CarEvent | None:
    return next((event for event in rest if event.what in names), None)


def judge_kerbs(month: ParkRun, load: ParkRun) -> list[tuple[str, str, Verdict]]:
    last = month.counts[-1]
    cities = [last.town(town) for town in range(3)]
    undrawn = sum(city.undrawn for city in cities)

    from_home = [(start, rest) for start, rest in month.standing if not start.homeward]
    stood_at_kerb = [(start, rest) for start, rest in month.standing if start.spot is not None and not start.on_lot]
    stood_on_lot = [(start, rest) for start, rest in month.standing if start.on_lot]
    outs = [event for event in month.events if event.what == "out"]
    left_behind = [event for event in outs if event.spot is not None or event.bay is not None or event.kept_bay is not None and event.bay is not None]
    at_its_spot = sum(start.kerb == start.spot for start, _ in stood_at_kerb)

    gave_up = [(start, end) for start, rest in from_home if start.spot is not None and (end := first(rest, "gave up", "out")) and end.what == "gave up"]
    moved_in_wait = sum(end.spot != start.spot for start, end in gave_up)

    parked = [event for event in month.events if event.what == "parked"]
    away = [event for event in parked if not event.homeward]
    at_stores = [event for event in away if event.purpose in (SHOP, CLINIC)]
    on_lots = sum(event.on_lot for event in at_stores)
    too_far = [event for event in away if event.spot is not None and not event.on_lot and far(event.spot, event.kerb) > SPOT_TILES]
    homecoming = [event for event in parked if event.homeward and event.place != "-"]
    home_spots = [event for event in homecoming if event.spot is not None]
    far_home = [event for event in home_spots if far(event.spot or "", event.place) > SPOT_TILES]
    stayed = sum(event.spot is not None for event in month.events if event.what == "put away" and not event.kept_bay)

    razed = month.mishaps["k23"] + month.mishaps["k23b"]
    look = month.mishaps["t15c"][0].detail if month.mishaps["t15c"] else "no look"
    out_of_walk = re.search(r"(\d+) moved, (\d+) with the car out of walk", look)
    cleared = next(count for count in month.counts if count.tick == razed[-1].tick + 1)
    closed_then = sum(town.closed for town in cleared.towns)
    two_passes_on = next(count for count in month.counts if count.tick >= cleared.tick + 3 * HOUR_TICKS)
    closed_later = sum(town.closed for town in two_passes_on.towns)

    lost = [month.by_peep[mishap.peep] for mishap in month.mishaps["27"] if mishap.peep is not None]
    lifts = [event for events in lost for event in events if event.what == "lift"]
    lifts_drawn = sum(event.spot is not None or event.bay is not None for event in lifts)
    both = sum(event.spot is not None and event.bay is not None for event in month.events)

    tick = load.counts[0].tick if load.counts else -1
    saved = next((count for count in month.counts if count.tick == tick), None)
    same = saved is not None and load.counts[0].towns == saved.towns and load.counts[0].parks == saved.parks

    lot_bays = [park for park in last.parks if park.town == LOT_TOWN]
    lot_held = sum(park.held for park in lot_bays)
    lot_room = sum(park.bays for park in lot_bays)

    return [
        ("k14", "more cars than places", (undrawn > 0 and all(city.kerbs > 0 for city in cities), f"{sum(city.kerbs for city in cities)} at a kerb and {undrawn} undrawn of {sum(city.cars for city in cities)} in 3 cities")),
        ("k15", "stays until it pulls out", (bool(stood_at_kerb) and bool(outs) and not left_behind, f"{len(stood_at_kerb)} set off from a kerb place, {len(left_behind)} of {len(outs)} pulled out and kept a place")),
        ("k16", "pulls out where it stood", (at_its_spot * 10 >= len(stood_at_kerb) * 9, f"{at_its_spot} of {len(stood_at_kerb)} on the tile it stood on")),
        ("k17", "sets off from a store's lot", (bool(stood_on_lot) and all(start.kerb != start.spot for start, _ in stood_on_lot), f"{len(stood_on_lot)} pulled out at a kerb by the lot")),
        ("k18", "waits too long", (bool(gave_up) and moved_in_wait == 0, f"{len(gave_up)} gave up at home, {moved_in_wait} lost the place")),
        ("k19", "arrives at a place", (bool(away) and not too_far, f"{sum(event.spot is not None for event in away)} of {len(away)} found a place, {len(too_far)} further than {SPOT_TILES} tiles")),
        ("k20", "arrives at a store with a lot", (on_lots > 0, f"{on_lots} of {len(at_stores)} shoppers on the lot")),
        ("k21", "arrives home", (bool(home_spots) and not far_home and stayed > 0, f"{len(home_spots)} of {len(homecoming)} found a place, {len(far_home)} too far from home")),
        ("k22", "its place closes", (0 < closed_then and closed_later < closed_then, f"{closed_then} closed under a car after the clearing, {closed_later} three hours later")),
        ("k23", "the owner moves or is gone", (len(razed) > 1 and out_of_walk is not None and out_of_walk[2] == "0", f"{len(razed)} homes cleared. Later {look}")),
        ("k24", "car lost, owner lifted home", (bool(lifts) and lifts_drawn == 0, f"{len(lifts)} lifts, {lifts_drawn} with a car drawn")),
        ("k25", "one place a car", (both == 0 and not month.off(), f"{both} of {len(month.events)} events with a bay and a kerb, {len(month.off())} faults: {'; '.join(month.off()[:3])}")),
        ("k28", "save and load", (same and not load.off(), f"the same cars in {len(load.counts[0].towns) if load.counts else 0} towns: {same}, {len(load.off())} faults after it")),
        ("k29", "a lot takes cars with no kerb", (0 < lot_held <= lot_room // 2 + 2, f"{lot_held} of {lot_room} bays held in the town with a lot")),
    ]


def judge_tall(month: ParkRun) -> list[tuple[str, str, Verdict]]:
    kept = [(start, rest) for start, rest in month.standing if start.kept_bay is not None]
    reached = [(start, end) for start, rest in kept if (end := first(rest, *PARKED))]
    in_it = sum(end.bay == start.kept_bay for start, end in reached)
    removed = next(iter(month.mishaps["t13"]), None)
    removed_tick = removed.tick if removed else 0
    lost_bay = [end for start, end in reached if end.bay != start.kept_bay]
    lost_with_house = sum(end.tick >= removed_tick for end in lost_bay)

    from_bay = [(start, rest) for start, rest in month.standing if start.bay is not None]
    from_mouth = sum(start.kerb in month.mouths_of[start.bay.rsplit(" ", 1)[0]] for start, _ in from_bay if start.bay)
    waits = {
        in_bay: [end.tick - start.tick for start, rest in month.standing if (start.bay is not None) is in_bay and (end := first(rest, "gave up", "out")) and end.what == "gave up"]
        for in_bay in (True, False)
    }
    shortest_bay, shortest_kerb = min(waits[True], default=0), min(waits[False], default=0)

    over_full = [park for count in month.counts for park in count.parks if park.held > park.bays]
    full = {park.tile for count in month.counts for park in count.parks if park.held == park.bays}
    at_kerbs = [count.town(TALL_TOWN).kerbs for count in month.counts if any(p.held == p.bays and p.town == TALL_TOWN for p in count.parks)]
    fewest_at_kerbs = min(at_kerbs, default=0)

    start_tick = month.counts[0].tick - 1000
    built = start_tick + HOUSES_BUILT
    before = [count for count in month.counts if count.tick <= built][-1].town(TALL_TOWN)
    after = next(count for count in month.counts if count.tick >= built + 3 * HOUR_TICKS).town(TALL_TOWN)

    razed = month.mishaps["t15"] + month.mishaps["t15b"]
    town_took = month.mishaps["t15b"]
    return [
        ("t11", "comes home to its bay", (in_it > 0 and len(lost_bay) == lost_with_house, f"{in_it} of {len(reached)} stood in the bay kept for them, {lost_with_house} lost it with the car park")),
        ("t11b", "sets off from its bay", (0 < from_mouth == len(from_bay), f"{from_mouth} of {len(from_bay)} pulled out at a mouth of their car park")),
        ("t11c", "waits longer in a bay", (shortest_bay >= BAY_WAIT_TICKS > shortest_kerb > 0, f"gave up after {shortest_bay} ticks in a bay, {shortest_kerb} elsewhere")),
        ("t12", "the car park is full", (bool(full) and not over_full and fewest_at_kerbs > 0, f"{len(full)} tiles full at some count, {len(over_full)} over, {fewest_at_kerbs} cars or more at a kerb then")),
        ("t12b", "a new house fills", (after.bays > before.bays and after.bays <= 5 * HOUSE_BAYS, f"{before.bays} in bays before it, {after.bays} three hours later, {before.kerbs} then {after.kerbs} at a kerb")),
        ("t13", "the house is removed", (removed is not None and "gone" in removed.detail, removed.detail if removed else "none removed")),
        ("t15", "a block comes down", (len(razed) > 1 and all("without a bay" in mishap.detail for mishap in town_took), f"{len(razed)} homes cleared, {len(town_took)} owners gone with their bay")),
    ]


def main() -> int:
    root = Path(sys.argv[1])
    month, load = ParkRun(root / "month"), ParkRun(root / "load")
    rows = judge_kerbs(month, load) + judge_tall(month)
    for row, case, (passed, detail) in rows:
        print(f"{row:>4}  {'ok' if passed else 'FAIL':<4}  {case:<28}  {detail}")
    failed = [row for row, _, (passed, _) in rows if not passed]
    print(f"{len(rows) - len(failed)} rows hold, {len(failed)} fail{': ' + ' '.join(failed) if failed else ''}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
