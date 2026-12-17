"""Judge the council rows of docs/design/tall-blocks.md from the logs `park_rows.sh` left.

Reads what `peeps_council` printed under each `mark,` line and prints a line a row. Ends with 1 when a row fails.

  python3 tools/cars/park_council.py <work dir>
"""

import re
import sys
from dataclasses import dataclass, field, replace
from pathlib import Path

from rows import Verdict

PAY_PER_CAR = 3
ALLOTMENT_PERCENT = 10
BLOCK_BAYS = 9

PASSES = re.compile(r"  commute passes this month: (\d+), free bays in the parking house with the most (\d+)")
PARKED = re.compile(r"  cars in car parks over the passes this month:(.*)")
BUDGET = re.compile(r".* \(town \d+\): .*, budget (\d+) a month, .*")
ITEM = re.compile(r"  parking: .* \| now .* \| wanted (\d+) worth (\d+) age \d+ met (\S+) last (\w+) unmet (\d+) paid (\d+)(.*)")
IDLE = re.compile(r"    idle (\d+) months")
COMPANY = re.compile(r"c(\d+)=(-?\d+)")
EARNED = re.compile(r"  earned at the last review:(.*)")
SUMS = re.compile(r"(  commute passes|  cars in car parks|  parking:|    rings:|    idle|.*\(town \d+\):).*")


def by_company(text: str) -> dict[int, int]:
    return {int(company): int(count) for company, count in COMPANY.findall(text)}


@dataclass(frozen=True)
class Item:
    wanted: int
    worth: int
    last: str
    unmet: int
    paid: int
    earned: dict[int, int]
    idle: int


@dataclass
class Look:
    """The first print of a town's council under a mark."""

    lines: list[str] = field(default_factory=list)
    heads: int = 0
    budget: int = 0
    passes: int = 0
    free: int = 0
    parked: dict[int, int] = field(default_factory=dict)
    item: Item | None = None

    def read(self, line: str) -> None:
        budget = BUDGET.fullmatch(line)
        self.heads += budget is not None
        if self.heads > 1:
            return
        self.lines.append(line)
        if budget:
            self.budget = int(budget[1])
        elif passes := PASSES.fullmatch(line):
            self.passes, self.free = map(int, passes.groups())
        elif parked := PARKED.fullmatch(line):
            self.parked = by_company(parked[1])
        elif item := ITEM.fullmatch(line):
            wanted, worth, _, last, unmet, paid, rest = item.groups()
            self.item = Item(int(wanted), int(worth), last, int(unmet), int(paid), by_company(rest), 0)
        elif self.item is not None and (idle := IDLE.fullmatch(line)):
            self.item = replace(self.item, idle=int(idle[1]))

    @property
    def cars(self) -> int:
        """Cars standing in the town's car parks on average over the month's passes."""
        return -(-sum(self.parked.values()) // max(self.passes, 1))

    @property
    def pay_due(self) -> int:
        """What the review after this print should pay, from the sums alone."""
        return min(self.budget * ALLOTMENT_PERCENT // 100, PAY_PER_CAR * self.cars)

    def says(self, text: str) -> bool:
        return any(text in line for line in self.lines)


def read_looks(folder: Path) -> dict[str, list[Look]]:
    looks: dict[str, list[Look]] = {}
    look: Look | None = None
    for line in (folder / "trace.txt").read_text(encoding="utf8").splitlines():
        if line.startswith("mark,"):
            look = Look()
            looks.setdefault(line.removeprefix("mark,"), []).append(look)
        elif look is not None:
            look.read(line)
    return looks


def shares_hold(parked: dict[int, int], item: Item) -> bool:
    """Whether each company got its share of the pay by its parked cars, to within a euro."""
    cars = sum(parked.values())
    return all(abs(item.earned.get(company, 0) - item.paid * count / cars) <= 1 for company, count in parked.items())


def judge(looks: dict[str, list[Look]], loaded: Look) -> list[tuple[str, str, Verdict]]:
    def one(name: str) -> Look:
        return looks[name][0]

    asked = next((review for review in range(1, 5) if one(f"ask_{review}").item is not None), None)
    wish = one(f"ask_{asked}").item if asked else None
    room_asked = [review for review in range(1, 5) if one(f"room_{review}").item is not None]
    unmet, built = one("unmet").item, one("built").item

    before, paid = one("paid_before"), one("paid")
    poor_before, poor = one("poor_before"), one("poor")
    months = [one(f"month_{review}") for review in range(1, 15)]
    no_pass = one("no_pass")
    gone_before, gone, gone_paid = one("gone_before"), one("gone"), one("gone_paid")
    saved = [line for line in one("saved").lines if SUMS.fullmatch(line)]
    loaded_lines = [line for line in loaded.lines if SUMS.fullmatch(line)]
    last_hour, month_end = max(looks["hour"], key=lambda look: look.passes), one("month_end")
    month_paid = month_end.item.paid if month_end.item else 0
    idle_11, idle_12 = one("idle_11").item, one("idle_12").item
    paid_months = sum(look.item is not None and look.item.paid > 0 for look in months)

    return [
        (
            "17",
            "asks for a parking house",
            (
                wish is not None and wish.wanted == BLOCK_BAYS and not room_asked,
                f"asked at review {asked} for {wish.wanted if wish else '-'} free bays, {len(room_asked)} of 4 reviews asked in a city with a house",
            ),
        ),
        (
            "17b",
            "met by a house with room",
            (
                unmet is not None and built is not None and (unmet.last, built.last) == ("unmet", "met"),
                f"{unmet.last if unmet else '-'} before a house, {built.last if built else '-'} with one",
            ),
        ),
        (
            "20",
            "pays each company for its cars",
            (
                paid.item is not None and len(before.parked) == 2 and abs(paid.item.paid - before.pay_due) <= 1 and shares_hold(before.parked, paid.item),
                f"{before.parked} over {before.passes} passes, {before.cars} cars, paid {paid.item.earned if paid.item else '-'}, due {before.pay_due}",
            ),
        ),
        (
            "20b",
            "no more than its budget",
            (
                poor.item is not None and poor_before.pay_due < PAY_PER_CAR * poor_before.cars and poor.item.paid == poor_before.pay_due,
                f"{poor_before.cars} cars, paid {poor.item.paid if poor.item else '-'} of {poor_before.budget // 10} at most",
            ),
        ),
        (
            "20c",
            "a whole month",
            (
                last_hour.passes > 40 and abs(month_paid - last_hour.pay_due) <= max(2, last_hour.pay_due // 50),
                f"{last_hour.passes} passes, due {last_hour.pay_due} just before its end, paid {month_paid}",
            ),
        ),
        (
            "19",
            "goes on and pays, met or not",
            (
                paid_months == len(months) and months[0].item is not None and months[0].item.idle == 0,
                f"{paid_months} of {len(months)} reviews paid, {sum(look.item is not None and look.item.last == 'met' for look in months)} of them met",
            ),
        ),
        (
            "22",
            "ends when no car parks there",
            (idle_11 is not None and idle_11.idle == 11 and idle_12 is None, f"held after 11 such months {idle_11 is not None}, after 12 {idle_12 is not None}"),
        ),
        (
            "14",
            "no city any more",
            (one("no_city").item is not None and one("no_city").item.idle == 1 and one("no_city").item.paid == 0, "counts towards the end, no pay"),
        ),
        (
            "23",
            "a month with no pass",
            (
                no_pass.item is not None and paid.item is not None and (no_pass.item.paid, no_pass.item.unmet, no_pass.item.last) == (0, paid.item.unmet, paid.item.last),
                f"unmet months {paid.item.unmet if paid.item else '-'} before, {no_pass.item.unmet if no_pass.item else '-'} after, paid {no_pass.item.paid if no_pass.item else '-'}",
            ),
        ),
        (
            "24",
            "lobby and tender",
            (
                one("lobby").says(": ok, price") and one("lobby").item is not None and one("lobby_room").says("free bays") and one("bid").says("never put to tender"),
                "lobbied in a city with no house, refused in one with room, a bid refused",
            ),
        ),
        (
            "25",
            "a company ends",
            (
                2 in gone_before.parked and 2 not in gone.parked and gone.parked.get(1) == gone_before.parked.get(1) and gone_paid.item is not None and set(gone_paid.item.earned) == {1},
                f"{gone_before.parked} before, {gone.parked} after, paid {gone_paid.item.earned if gone_paid.item else '-'}",
            ),
        ),
        ("26", "save and load", (len(saved) >= 4 and saved == loaded_lines, f"{len(saved)} lines of the council, {sum(a == b for a, b in zip(saved, loaded_lines))} the same after a load")),
    ]


def main() -> int:
    root = Path(sys.argv[1])
    rows = judge(read_looks(root / "council"), read_looks(root / "council_load")["loaded"][0])
    for row, case, (passed, detail) in rows:
        print(f"{row:>4}  {'ok' if passed else 'FAIL':<4}  {case:<30}  {detail}")
    failed = [row for row, _, (passed, _) in rows if not passed]
    print(f"{len(rows) - len(failed)} rows hold, {len(failed)} fail{': ' + ' '.join(failed) if failed else ''}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
