# Freight departures on call

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

Step 3 of [industry-orders.md](industry-orders.md): a booked freight departure with nothing to carry stays in, and the
line window says what each departure carried. Lines keep their times (user, 2026-11-13 and 2026-11-16). The user gave
the go on 2026-11-16 to build without further rounds, so the rules below are my defaults inside the agreed design. Each
default the user may want to change is marked (default). Claims and depot idling are in
[../lines-departures.md](../lines-departures.md).

## The rules to build

- Which lines. A line none of whose vehicles has passengers or mail as its main cargo (default: mail runs as
  passengers do, since it follows towns, not industry needs). Main is the cargo a vehicle has the most room for by
  weight, so a freight plane's small mail hold does not count (default, 2026-11-17). Every timetable mode.
- When it is asked. Each time a vehicle would move for a departure: leaving the depot for it, leaving a terminus stop
  on it, or running over empty for one at the other end. Asked at that moment, from saved state only.
- The call. The vehicle runs when, for some cargo it carries, all of these hold:
  - To carry: what it has aboard, plus what waits for the line at the stops its vehicles load that cargo, less the
    free room of the line's other vehicles already under way. A stop that no vehicle has loaded at yet counts the
    producer stores in its reach, so a new line's first run starts.
  - Somewhere to take it: a stop of the line where its vehicles unload that cargo has room for it now. A stop with no
    industry taking the cargo, a transfer or houses, always has.
  - Worth the run: what there is to carry fills the vehicle's room for that cargo, or there is any and a taker of it
    on the line is low. Low is a stock under 2 peep days of its need (default), at a store also under half its room,
    where a full store takes deliveries again, since a busy store's whole room can hold under 2 days (2026-11-19). A
    founding draw leaves a store at that line ([town-needs-everyone-buys.md](town-needs-everyone-buys.md)). A full
    store that takes no deliveries is never low. A stop with no industry taker counts as low, so a feeder runs
    whenever cargo waits.
- A day without a run (default, 2026-11-17). When no vehicle of the line has run for a full peep day, the next
  departure with any load and somewhere to take it runs, full or not. Else a vehicle bigger than two days of its
  producer's output, behind a buyer that is never low, would never leave, since the store holds two days and a stop
  left waiting loses cargo. It also starts a new line. So a freight line runs at least once a day while there is
  anything to carry and room for it.
- A vehicle waiting at a stop with freight aboard unloads there as soon as that stop has room, before it leaves.
  Freight it loaded at that stop stays aboard.
- Full load orders (user, 2026-11-17: transfer feeders only). On a freight line a full load order holds the vehicle
  only where its cargo goes on to a transfer: every stop it next gets off at takes it by a transfer order. A
  transfer stop has no buyer that runs low, so a feeder can wait for a full vehicle. Anywhere else the order
  holds nothing and the orders window greys it out with a tooltip. The call already waits for a full load
  or a low buyer, and producers make only what buyers need ([linked-production.md](linked-production.md)). A small
  buyer's producer makes a few units a day and would never fill a truck. Found on the standing save, where a
  medicine truck with 225 of 230 aboard waited for good while its clinic stood empty.
  - A full load order already set on a buyer line keeps its text in the list and holds nothing (default).
  - The cargo type load window is not greyed (default).
- A line whose takers are all gone or switched off stays in, and says that nobody buys the cargo. It ran every
  departure until 2026-12-16, which cost money for nothing. One whose freight changes to another vehicle still runs.
- No call. The departure is marked stayed in, so no other vehicle takes it and the strip never calls it uncovered. The
  vehicle holds the next departure it can reach and waits in the depot, freight aboard or not, or in the stop when it
  has no depot in reach (2026-12-16, [freight-waits-off-a-line.md](freight-waits-off-a-line.md)).
- Freight aboard that no stop has room for no longer rides back and forth. The vehicle waits at its terminus until a
  taker has room.
- What the player sees:
  - On the map, the vehicle stays in the depot.
  - Its status bar and the vehicle list word say why, "Nothing to carry" or what else
    keeps it ([freight-waits-off-a-line.md](freight-waits-off-a-line.md)).
  - The line window's departure list shows, per departure, yesterday's load in tonnes where a passenger line shows
    riders, and "stayed in" for one that did not run.
- Needs N and the supply and piling rows stay as they are. A typed time too many now costs nothing, since it stays in.

## What follows in play

- A coal train sized to a day of its mine runs once a day, when a load waits, and more often only while the power
  station is low.
- The village truck: three stores that hold a week each call it about every five days, and its other departures stay
  in.
- A truck sits in its depot on a line whose buyer is full. The industry window of the buyer and the truck's status bar
  give the two halves of the reason.

## Checks

- Standing save or Fuenteautillos, a freight line with several departures a day: with the taker full, every departure
  stays in. With the taker low and a part load waiting, one runs. With a full load waiting and room, one runs, and a
  second vehicle stays in.
- A new line's first vehicle leaves the depot for a producer's store. Freight aboard with every taker full waits at
  the terminus. A passenger line and a mail line run every departure.
- A reload keeps a stayed in departure and the day's loads. Sync 16 months, regress with the bench.

## Built (2026-11-17)

- jgrpp 4418feb651 to 5f7bc460a3, 13 commits, save v79. Code rules in [../lines-on-call.md](../lines-on-call.md).
- Three things found on the standing save and fixed before merging:
  - A full load order held a medicine truck for good, hence the full load rule above.
  - A buyer whose intake was closed because it was full dropped out of the call, so its line ran every departure with
    freight nobody took. A buyer with a closed intake now counts as a buyer with no room.
  - A small town's store had a need that rounded to 0, so its producer made nothing
    ([linked-production.md](linked-production.md)).
- From the last review:
  - A vehicle about to run empty to the other end no longer counts cargo at the stop it would drive away from.
  - A train with no wagons runs as without the call.
  - A buyer that never opens again keeps its line in for good, where before the line ran every departure for nothing
    (default).
- Standing save, 4 months, the medicine line with its clinic full: both trucks read "Holding medical supplies, Clinic
  is full" at the lab stop, the call reads no room, and line 38 shows 13 departures stayed in of 13 and none missed.
  The pharma lab reads linked. `check_caches` is clean.
- `regress.sh` at 4 months before the last rebase: server and client match, play and reload pass, bench 7.60 s
  against stock 7.70 s.
- `regress.sh` at 16 months on the merged 5f7bc460a3: server and client match over 1039 s, play and reload pass.
  The bench read 16.5 s on a PC at load 70. Run alone it reads 8.7 s, the same as a build from before step 2
  (d5a8b0a9b4, 8.8 to 9.1 s), with stock at 4.1 s.
- Full load for transfer feeders, jgrpp f849d988ce, on the standing save's clothes truck line: with a plain unload
  at the department store the first truck left at 08:20 with 6.8 t of 26 t. With a transfer order there it stayed
  with 69 of 260 aboard, reading "Loading clothes, full in about 3 h", and left full at 12:03.
- Money: freight runs fall to what buyers need, and on the standing save freight earned half what it did before the
  call ([town-needs-money.md](town-needs-money.md), Freight on call measured).
