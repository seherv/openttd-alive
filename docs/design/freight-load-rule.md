# When a vehicle without a line leaves with its load

Decided 2026-12-17 (user): the 80% rule as the default, and a full load order for players who want to wait longer.
Read before changing when a freight vehicle without a line leaves its depot. The call and the book it reads are in
[freight-waits-off-a-line.md](freight-waits-off-a-line.md).

## Why

The rule before it let a vehicle out for a low buyer at a quarter load, counted for each cargo alone, or with anything
after a peep day. A food truck with four holds drove its whole round for 1 or 2 units of one food. Measured over 4
months on a copy of the user's save, waiting at shut doors free in both:

| Round of the food truck | Rule before | 80% of the whole truck |
|---|---|---|
| Four towns | +901 | +994 |
| San Juan, Túnido, Casas | +1,944 | +2,316 |
| Villages only | -910 | +230 |

Two farm trucks on the same save went from -775 and -474 to +431 and +95. No shop on a round ran out at 80%.

## The rules

- The load is counted over the whole vehicle, every freight cargo together, against what fills it or its buyers.
- It leaves when the load reaches 80% of that.
- It leaves earlier when a shop or a company fuel tank is about to run out (under a peep day of its use left), the load
  has some of what it lacks, and the load is at least a quarter of the whole vehicle.
- Nothing else lets it out: a day's wait alone does not.
- A full load order at one of its pickups replaces both rules. It waits in its depot until the cargoes loaded there are
  full, all of them or any one as the order says, with no early start. Full means the hold, or all its buyers can
  take.
- On a line nothing changes: departures space its runs, and a full load order holds only a feeder to a transfer.

## Picks (each can change)

- The quarter under an early start, so a shop short of one food never calls the truck for a unit or two.
- Factories never start it early. A bakery or abattoir uses up whatever it gets, so it always reads as about to run out
  and would call its truck out with every few units.
- Full is counted against all a buyer can hold, not its room now, so a buyer kept half stocked by others never calls.
- The wait is in the depot, where it is free, and not at the pickup.

## The early start, measured

Built and measured 2026-12-17 on the same copy of the user's save, 4 months, profit of each truck. The quarter for
shops and fuel tanks only is the rule in force. The quarter for every buyer was the first build:

| Round | Shops and tanks, a quarter | Every buyer, a quarter | Every buyer, half | None |
|---|---|---|---|---|
| Food truck, four towns | +654 | +1,170 | +690 | +994 |
| Food truck, San Juan, Túnido, Casas | +2,443 | +2,333 | +2,291 | +2,316 |
| Food truck, all towns | +676 | +928 | +1,006 | +535 |
| Food truck, villages only | -88 | +33 | +314 | +230 |
| Grain truck to the bakery | +394 to +433 | -458 to -572 | +143 to +191 | +398 to +470 |
| Livestock truck to the abattoir | +92 to +97 | -285 to -330 | -12 to -25 | +92 to +95 |

- For every buyer, the grain and livestock trucks started early every time: a bakery or abattoir that gets less than
  it uses is always under a peep day, so each start carried 8 of 30. For shops and tanks only they never do.
- One game says little about the food truck: the same rule ends hundreds apart when only the random draws differ.

So the shops and tanks rule was played 8 months in 8 games per setting, each with its own draws (2026-12-17, 64 games).
Average profit of the food truck, with the lowest and highest game:

| Least load for an early start | Four towns | Villages only |
|---|---|---|
| None, always 80% | +1,422 (1,222 to 1,692) | +291 (-93 to 552) |
| Half | +1,368 (651 to 2,046) | +174 (-215 to 700) |
| A third | +1,459 (961 to 2,265) | +225 (12 to 638) |
| A quarter, in force | +1,224 (599 to 1,836) | +191 (-39 to 645) |

- No setting beats another by more than the draws move it. The quarter averages 100 to 200 under no early start, with
  an error of 110 to 160 on that gap.
- Averaged over the games, shops on the round are empty 0 to 2% of the time with an early start and 0 to 4% without.
- The grain and livestock trucks make +914 to +973 and +202 to +312 in all 64 games.
