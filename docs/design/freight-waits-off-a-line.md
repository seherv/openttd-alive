# Freight waits in a depot without a line

Raised 2026-12-15 (user): three food trucks of a game lost money, driving their loop all day full or empty. Only a
vehicle on a line asks the call ([freight-departures-on-call.md](freight-departures-on-call.md)) and waits in a depot,
and a one-off truck has no line.

Measured on a copy of that save, 5.5 months, three trucks: about 33,100 lost off a line, 13,700 on lines with the shop
as full in both, and driving down 80 to 90%. What stays lost is mostly one truck that waits at the shop, not in the
depot, with food aboard the shop has no room for, at full running cost.

With the book built on the same copy (2026-12-16, trucks on lines) the loss is 2,670, and the shop never runs out. The
load cap and the drop-off fix alone gave 5,900. The rest came from waiting in the depot with freight aboard and from
keeping a go-ahead once given (rows 31 and 52).

Found on the way, in the game since the call was built: a vehicle with several pickups before its drop-off always ran
while empty, since the call read only the first stop after each pickup. Fixed in the worktree.

## Decided (user, 2026-12-15)

- No vehicle is forced onto a line and none gets one by itself. A freight vehicle with orders of its own waits in the
  depot when there is nothing to carry, with no number, colour, timetable or row in the Lines list. Make line stays for
  routes with several vehicles or set times.
- A vehicle can wait in the depot with freight aboard that no stop has room for, on a line and off one.
- Asked whether planning ahead can avoid that: yes, mostly. A vehicle loads only what its buyers have room for. What
  is left over then comes from a buyer that filled up while the vehicle was under way.
- A lone bus or mail truck keeps running all day, since people count on it coming by.
- 2026-12-16: every buyer keeps a book of the freight on its way to it, picked over counting only vehicles with the same
  orders. In doubt on a rule, do what real logistics does ("as simple as logistics being properly handled").

## Picks (each can change)

- The player's times win: a vehicle on JGR's scheduled dispatch runs as today, and so does one with refit orders.
- No depot in reach (none found, or farther than 64 tiles and than half its loop): it drives its loop as today, and its
  orders window says so.
- It waits in the depot nearest its last drop-off, as a line's vehicles wait nearest their terminus. That depot becomes
  its base, as any depot visit does today.
- Full load orders and the load it leaves with: [freight-load-rule.md](freight-load-rule.md).
- At a shut door with freight for it, it waits at the door as today. It leaves its depot only to arrive at an open one.
  It is free ([receiving-hours.md](receiving-hours.md)).
- A lone vehicle leaves its depot at any hour, as its crew works round the clock.
- Room is counted as it is now, not as it will be on arrival. A buyer's room is days of its use, a trip is hours.
- A vehicle that leaves a line while it waits in a depot starts, as today, and waits by itself after its round.

## Blueprint (2026-12-16, third version)

The first two versions had each vehicle work out the others' freight from their orders, and each check found a hole in
that. This one held in its check (2026-12-16), and the 13 corrections from it are written in below. It does what a
haulier does: a load is planned before the truck leaves, with the shop's room set aside for it and the freight at the
farm claimed, and one book holds every plan.

### Terms

- Buyer: one industry input, one company's fuel tank at a depot or at an airport, or its power credit at a power station.
- Free stop: a stop where any amount gets off (a transfer, houses, an unload order with no taker). It has no book entry.
- Drop-off: a stop of its orders where somebody takes the cargo, not the stop it was loaded at. Freight with a destination
  goes to its own stop, the rest to the first drop-off ahead. At a stop with several takers the shares follow the split
  the delivery makes.
- Plan: one per vehicle and freight cargo, while it has any aboard or a pickup ahead. It holds shares (an amount set
  aside per buyer), claims (what it goes to fetch, per pool), fetches (the pickups still ahead on the run it was let go
  for), short (freight aboard with no room, and the buyers ahead that can take it) and when it was last at a stop.
- Pool: what a claim is on. Freight at a station for one next stop, freight there for any stop, or what a producer still
  keeps in its own store. A claim takes them in that order, and no more than its vehicle may load.
- Out or waiting: a plan is out from the moment its vehicle is let go until its round ends. A waiting one has no shares
  and no claims, only its freight aboard as short.
- A plan whose vehicle is stopped or wrecked, or was last at a stop over a peep day ago (two for a ship), sets nothing
  aside until its vehicle is at a stop again.
- Free room at a buyer = its room less every share of other plans, whichever company they belong to, as the shop itself
  knows what it ordered. Freight aboard a waiting vehicle also leaves the short of its company's plans out. Freight to
  fetch leaves all short of its company, but never less than what its own plan set aside.
- Supply at a pickup = its pools, less the claims of other plans. The stop just passed is left out when the run found
  nothing there, as today.
- Load = freight aboard that free room takes, plus the smaller of supply, space and the free room left after that.
- The call runs when the load is above 0 and either fills the vehicle, or a buyer is low, or the vehicle waited a peep day
  and all it has aboard fits, or a peep day passed since the last run for that cargo at that pickup and all of it
  fits. Full means the smallest of space, its depth cap and the most its buyers can ever take.
- Off a line the whole vehicle's load decides instead ([freight-load-rule.md](freight-load-rule.md)).
- Round end: it leaves a drop-off, or a stop where its freight changes vehicles, and no stop before its next pickup
  takes what is aboard. Where freight only changes vehicles, a load with room at a drop-off ahead drives on to it,
  whatever it picks up before. Any stop ends the round in row 54.
- Outlet: who takes freight is asked per stop it is loaded at. A taker at that stop itself never counts, since freight
  never gets off where it was loaded. The answer is a drop-off at another stop, else a taker further on, reached by
  another vehicle: the stop's planned routes say so, and with none planned the links other vehicles load the cargo on.
- Room further on = the free room of those takers, less what already waits for them at the stop where it changes. So a
  feeder brings what they can use, and nothing piles up there. Its shares are written for them like for any taker, so
  two feeders count each other. A taker that takes any amount lifts the cap. What another vehicle goes to fetch there
  has its room set aside already, so it counts once. A load keeps its shares until the last of it is off.
- A waiting feeder's freight goes before what other feeders still fetch for the same takers. It never holds back the
  vehicle that carries it on, since what waits at the stop where it changes is nearer and each will wait for the other.
- No buyer: no stop it loads at has an outlet. The call and the load cap read it from the same lap.

### Cases

| # | Vehicle | State | Does |
|---|---|---|---|
| 1 | Off a line, freight | round end, call stays, depot in reach | goes to the depot and waits |
| 2 | as 1 | round end, call runs | plans the load, drives on to its next order |
| 3 | as 1 | leaves a pickup, full, part full or empty | drives on, its claims there end |
| 4 | as 1 | drop-off with more freight for a stop before the next pickup | drives on |
| 5 | as 1 | round end, freight aboard, no room anywhere | goes to the depot with it, short for all of it |
| 6 | as 1 | round end, call stays, no depot in reach | drives its loop, orders window says so |
| 7 | waiting in its depot | the call runs with what waits | plans, starts, and drives past the stops with nothing to fetch and no room for what it has, up to a conditional order |
| 8 | waiting, loaded | the call runs on what is aboard alone | starts straight to the stop with room |
| 9 | waiting | room for 1 of 100 aboard, buyer not low | stays |
| 10 | waiting | the buyer's door would be shut on arrival, now plus the drive by distance | stays until it arrives at an open one |
| 11 | waiting | owner presses Start | starts, waits again at its next round end |
| 12 | waiting | start refused (no power, no crew rule) | stays, its plan holds nothing until a start works |
| 13 | waiting | sold | record and plan go with it |
| 14 | waiting | orders cut under 2 stops, then typed again | stays through both, asks again with 2 stops |
| 15 | waiting | turned to passengers or mail, dispatch on, refit order | starts |
| 16 | waiting, train | wagons taken off, then put back | stays while nothing carries cargo |
| 17 | waiting or on its way | put on a line | the line takes it as idle in its depot or on its way, once the orders are shared |
| 18 | On a line, waiting | leaves the line | starts, as today |
| 19 | waiting, on its way or out | autoreplaced, template replaced, new front engine | the new front vehicle takes record and plan |
| 20 | waiting or on its way | owner stops it, sends it to a depot or sells it | the owner's order wins, record and plan go |
| 21 | on its way | the call now runs | goes in, then starts at its first check |
| 22 | on its way | depot removed or out of reach | another in reach, else drives on |
| 23 | Two trucks, one farm's load | one is out for it | the other stays, its claim comes second |
| 24 | Three loaded trucks, buyer holds less than one load each | buyer low | they go one by one, in the order they ask |
| 25 | Two farms, one plant with room for 100 | both ask | one goes, the other stays |
| 26 | Train and truck, one plant, two stations | train out with the plant's room | the truck stays |
| 27 | Loaded truck waits, room opens, an empty one asks first | any | the loaded one gets it |
| 28 | Empty vehicle out with 2,000 space, 100 waits at its farm | buyer has 500 | sets aside 100, a loaded truck gets the rest |
| 29 | Vehicle with a plan stopped by its owner, wrecked or lost for a day | any | holds nothing, plans again at its next stop |
| 30 | Passenger or mail led, company van, dispatch, refit orders | any | runs as today, plans what it loads |
| 31 | On a line, freight aboard with no room | next departure over an hour off, depot trip fits | goes to the depot with it |
| 32 | On a line, as 31 | no depot in reach | waits at the stop as today |
| 33 | On a line | people or mail aboard | waits at the stop until they are off, as today |
| 34 | Any company vehicle with orders | loading freight | loads at most its shares plus the free room, the shares grow as it loads |
| 35 | as 34 | a drop-off is a free stop, or nobody takes the cargo | no cap |
| 36 | as 34 | nothing left to load by plan, full load order that holds today | empty it keeps holding, with freight aboard it counts as full and leaves |
| 37 | as 34 | as 36, full load order that does not hold (on call) | counts as full and leaves |
| 38 | as 34 | buyer's door shut now | its room still counts |
| 39 | as 34, ship with a depth cap | both caps | the smaller |
| 40 | Arrives at a buyer with freight not planned (old save, plan dropped) | any | unloads what the stop has room for, as today |
| 41 | Buyer closes, is switched off or uses less | plans out for it | the sweep moves the shares to the next drop-off with room or turns them short |
| 42 | Freight train with a mail car | round end, mail aboard | ends its round, the mail rides along |
| 43 | Conditional orders | round end | reads the branch it takes next |
| 44 | Save and load, a client joins | any state | as before |
| 45 | Stop with two takers, one booked by another vehicle | delivers | the split decides, the part with no room turns short |
| 46 | A loaded one cannot leave (door shut on arrival, line departure hours off) | another loaded one waits | the other goes, since waiting sets no room aside |
| 47 | Waits over a peep day with freight aboard | room opens | it goes before any empty one |
| 48 | New truck for a farm no vehicle ever called at | waiting | the farm's own store counts, so it goes |
| 49 | Conditional orders with two next stops at the farm | asks | claims freight for either |
| 50 | Rival company's truck on its way to the shop | asks | its share counts, its freight with no room does not |
| 51 | Vehicle standing at the farm, another on its way with a claim | loads | first come, first served. The other's claim shrinks |
| 52 | On a line, let out of its depot or on an empty run | another took the freight or room on its way there | leaves with whatever it carries, so a trip already driven is used. Stays once nothing is left |
| 53 | On a line, its call stays | its next departure is under an hour off | goes to the depot all the same and takes a departure it can be back for, so its stop is free for a loaded one |
| 54 | On a line or off one | nobody at its stops buys the freight, and no other vehicle carries it on to somebody who does | stays in with whatever is aboard and says so. Runs again once a buyer is there |
| 55 | Off a line, its freight changes to another vehicle by its destination | at the stop where it changes | ends its round there, so it waits like any other |
| 56 | On a line or off one, waiting | its orders changed before it drove them, or it has waited for years | its stops stay linked while it waits, so freight that changes vehicles is sent its way |
| 57 | Any, the shop on its orders is also where another vehicle fetches | the shop is full, the other's taker has room | brings what the other's taker has room for, less what waits there for it |
| 58 | as 57 | the shop and the other's taker are full | stays |
| 59 | Feeder to a stop that has its own farm of the same cargo | another vehicle fetches there for a plant with room | runs for the plant's room, less what that farm already has waiting there |
| 60 | Picks up at a stop whose own plant buys the freight | no other stop buys it | stays in and says so, since it never gets off where it was loaded |
| 61 | Two pickups, one with a taker elsewhere and one with none | asks | counts only the freight of the first |
| 62 | Off a line, at a round end at its buyer | the buyer's door shuts at night | asks for the door at its next arrival there, a lap later |
| 63 | Waiting, its last stop refitted it | its links are kept | at its full capacity, not at the refit's |
| 64 | Waiting loaded, its start is refused | another loaded one waits for the same room | its freight holds back nobody until a start works |
| 65 | Stands at a stop for over a day, full load order | the sweep writes its plan | keeps its shares, since it is at a stop |
| 66 | Freight aboard for a stop that lost its taker | any | goes to the next taker on the lap, else further on, else it is short |
| 67 | Its company was bought | its first plan for the new owner | the old owner's short is not taken off the new owner's sum |
| 68 | Two feeders to one stop where freight changes | both ask | the second counts the first one's load |
| 69 | Feeder waits loaded, the pile where it changes fills the taker's room | the next vehicle asks | the next vehicle goes, then the feeder |
| 70 | One feeder waits loaded, another is empty | room opens further on | the loaded one goes first |
| 71 | Freight's path rides two stops of one vehicle before it changes | the vehicle asks | the pile at the second stop counts, not at the first |
| 72 | Off a line, several pickups and then its shop | another vehicle fetches at one of them | drives on to its shop, that stop ends no round |
| 73 | Off a line, two farms and then the stop where it changes, a small load | done at the second farm | drives on to the stop where it changes, and a restart goes there too |
| 74 | Feeder on its way, the next vehicle let go for the pile | the feeder loads | the pile and the next vehicle's plan count once |
| 75 | Long train puts freight off where it changes | another feeder asks meanwhile | what is not off yet still holds its room |
| 76 | Its stop has freight for its shop and for a taker further on that is full | loads | what rides to the full taker uses up the shop's room, so it is never more than that |
| 77 | Full load order that holds | nobody takes what waits there, but another of its stops has a taker | leaves without it |
| 78 | Aboard with no destination, only others' stops take it | no planned route leads on from its stops, as after an order edit | counts no room there, so nothing runs for it |
| 79 | Off a line, its next stop only takes freight off | leaves its depot empty | goes to its first stop with freight to fetch, with no detour there |

Left out: PeepsAI without a line, since it sells each of its freight vehicles that has none. Two-way freight can end a
round at either end, so its base can change, as a service visit changes it today.

### Parts

- The book (new `peep_freight_book.{h,cpp}`) owns every plan, and the sums of shares, short and claims by buyer and pickup.
  One function writes a plan: it leaves the vehicle's own entries out, then sets aside again from the free room ahead. An
  ask reads sums alone, since a waiting vehicle keeps no place in a queue.
- The call (`peep_line_call.cpp`) asks the book for a load and decides whether it runs. It writes nothing.
- The load cap (`economy.cpp`) asks the book for one vehicle and cargo, beside `ShipLoadRoom`.
- The wait (new `peep_freight_wait.{h,cpp}`) owns every vehicle off a line from round end to start: a record per vehicle.
- The depot trip (`peep_line.cpp`) is one search and one send that line and wait both call.
- The line keeps its members. Rows 31 to 33 change only its freight aboard checks.
- `VehicleWaitsInDepot(v)` answers for line and wait, in place of the line's own.
- The GUI: one status text per reason, one line beside Make line.

### Joins

| Join | Owner | Why both sides agree |
|---|---|---|
| Call and load cap | the book | both read free room from it, and the plan made by the call is what the cap loads |
| Buyer's room and freight at its stop | the book | a vehicle standing there keeps its share until the freight is off, so staged or door-held freight counts once |
| Book and cargo aboard | the load step | the plan is written after each reserve, at the end of each load round and on leaving, so the next vehicle at the stop reads it |
| Book and what no stop sees | the book's sweep | every 10 peep minutes it writes every plan again, spread over the ticks by vehicle number |
| Freed vehicle number | the vehicle's deletion, on a line or not | the plan and record go at once, so a new vehicle never takes them over |
| Line and wait | the two join commands | after the orders are shared they turn the record into the line's state. On failure the record stays |
| Wait and the owner's Stop | the record in its depot state | stopped in a depot with a record is the game's, else the owner's. The owner's Stop on it drops the record |
| Wait and the order index | the send | it moves the index past the stop it leaves. Row 8 skips to the stop with room |
| Wait and crews | `VehicleWaitsInDepot` | a waiting vehicle counts as in service, its crew gets off at its base, and its base is where it waits |
| Wait and link times | the arrival step | the last loading stop is cleared, so days parked never read as travel |

### Data

- Plan: vehicle, cargo, company, out or waiting, tick it was last at a stop or began to wait, shares (buyer, amount),
  claims (pool, amount), fetches (stations), short (amount, buyers).
- Buyer key: kind (industry input, depot tank, airport tank, credit: 4 values), industry, depot or station, input or cargo,
  company for tanks and credit. Two stops at one plant give one key.
- Pool key: kind (for one next stop, for any, a producer's store: 3 values), station or industry, next stop, cargo.
- Last run: a tick per pickup station and cargo, saved. Without it an hour and two days since the last run look the same.
- Wait record: vehicle, state (leaving the stop, on its way, in the depot, no depot in reach: 4 values), tick reached.
- Reason shown: worked out when drawn (nothing to carry, no room for what is aboard, shut on arrival, no depot, no
  stops), never stored.
- Save: plans and records in the peep chunk, sums rebuilt on load. An old save starts with no plans, and each vehicle makes
  one at its next stop. `XSLFI_PEEPS` 6 is claimed for it in [../peeps-save.md](../peeps-save.md).

### Invariants

- The sums equal the plans. Check: `peeps_check` adds them up again.
- When a share is set aside, the buyer's shares never pass its room. Check: a counter over all company vehicles.
- A vehicle's shares plus short cover all its freight aboard bound for buyers. Check: `peeps_check`.
- A record's vehicle is a front vehicle off every line, and stopped in a depot in that state. Check: `peeps_check`.
- With nobody pressing Stop, a stopped vehicle of a company has a record or a line. Check: counted monthly in the test.
- No buyer runs dry that had supply in reach. Check: the San Juan shop, a plant with two inputs, a long train route.
- Units sold per round, off a line, stay at a quarter of the vehicle or one round a day. Check: a counter at round end.
- Server and client agree. Check: plans and records in the tick digest, `sync_test.sh`.
- Nothing with freight aboard stands or waits over 3 peep days while a buyer ahead is low. Check: a counter in `peeps_check`.
- Cost: an ask reads sums. A waiting vehicle asks every 10 peep minutes, spread by index. One
  pass over a stop reads its buyers' room once. Under 2% on the standing save's bench, and one stop with 40 holders timed.

### Skeleton

1. The book, the call and the cap on lines, with the hard scene at once: three trucks from two farms to one plant, a train at
   another station of it, one truck stopped loaded, one wait over a day, a full load holder at a small buyer, a stop with
   two takers and an airport tank (rows 23 to 29, 31 to 41, 45 to 53). Then the San Juan copy (5,900 to match or beat), and
   `peeps_check` on the standing save over a year. Built 2026-12-16.
2. The wait off a line: the same scene off lines (rows 1 to 12), then the San Juan copy off lines.
3. Hand-overs driven through real commands, never by setting state: rows 13 to 22, 30 and 40 to 44, with a train, a ship and
   a plane.
4. The texts.

### Results

- San Juan copy, 2022-01-16 to 07-01, loss of its three food trucks: 33,070 € without lines before this, 13,744 € on
  lines before this, 2,669 € on lines now, 1,441 € without lines now. The shop never ran out in any of them.
- Off a line a truck beats the same truck on a line, since it asks every 10 minutes and takes a quarter load at least,
  where a departure runs for a low buyer with whatever there is.
- The plane test found rows 54 to 56: five of ten planes flew empty for ever, 4,500 € each in 6 days, as nobody bought at
  their airport. A route with no taker had counted as free to run, which stood in for freight that changes vehicles.
- The hub test found row 56: a truck given new orders while it waited had no link from the hub, so nothing called it.
- Hand-overs ran through commands: owner's stop, start, depot order and sale, Stop all and Start all, lines joined, left
  and made, orders cut and typed again, dispatch on and off, refit to passengers, wagons off and on, new front engine,
  autoreplace, a depot removed on the way. Planes and ships wait in their own depots. 0 breaks in the book or the waits.
- A save in the middle of the waits loads with the same waits and reasons.
- The review found rows 57, 59 and 68 to 71. A feeder piled 292 loads up at the stop where goods change trucks, as it
  read only the buyers' room. It now brings about 7 a run, the next truck takes them on, and nothing piles up.
- Two feeders in turn: the empty one starved the loaded one, as each counted the other's freight. The loaded one goes
  first now.
- Runs of two farms and of two shops found rows 78 and 79: bread with no destination rode round all day, and an empty
  truck left its depot for a stop that only takes freight off. Both gone.
- Orders edited with freight aboard for a far stop can cost 3 extra laps, until the routes are planned again. Accepted.
  Since 2026-12-16 freight whose own vehicle still goes there stays aboard ([exact-destinations.md](exact-destinations.md)
  Order edits).
- Cost, instructions a tick against the main build: San Juan 554-558k and 536-573k, the standing save 1,603k and 1,602k.
