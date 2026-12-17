# Receiving hours

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

Industries and stores that take deliveries only while someone is there to unload. Read before changing when an
industry accepts cargo or what a freight vehicle does at a closed door. The user picked direction A on 2026-11-17 ("a sounds good").

## Raised (user, 2026-11-17)

- "id like to start integrating all this logic in the game too. especially the thing about industries not receiving
  at whatever hours (though trucks are known for overnight trips so some of them certainly do?)", after a round on
  how the timetable modes and [freight-departures-on-call.md](freight-departures-on-call.md) map to real freight.
- The user also holds that fixed delivery times or deadlines are the real-world norm.

## Real receiving

- A plant that runs round the clock takes deliveries round the clock: steel mills, refineries, power stations, big
  distribution centres. Most other plants take them while a shift is in, often by booked dock slot.
- Trucks drive overnight to be at the door for the morning slot, and the driver sleeps in the cab when early. So the
  overnight trip and the closed door fit together.
- Town shops take deliveries early in the morning or in opening hours. Many European towns limit night deliveries
  for noise.
- Rail freight is set down in a siding at any hour and unloaded when the plant works.

## Proposal (mine, 2026-11-17)

- Whose hours. Receiving follows the hours classes of [industry-shifts.md](industry-shifts.md): round the clock at
  any hour, two shifts 06:00 to 22:00, the rest in their day shift. Stores in their opening hours plus an early
  hour. So this needs the shift badges, and is built with or after that step, else every steel mill shuts at night.
- Loading has no hours. Output already sits at the stop, so a pick-up at 03:00 works as today.
- At a closed door, three directions:
  - A, wait at the door (my pick). A vehicle that arrives outside hours waits at its stop until opening, as one does
    today at a full buyer. The call of step 3 also asks whether the door is open when the vehicle gets there, so a
    departure that would arrive closed stays in or leaves later. The player sees "Waiting, dairy opens 06:00".
  - B, yard drop. The stop takes freight at any hour and the plant takes it in at opening. Vehicles never wait, so
    hours show only as stock arriving late. Fits trains, hides the rule from road play, and is the bigger build.
  - C, hours steer the call only. No door ever shuts. Step 3 prefers departures that arrive in hours. Nearly
    invisible.
- Picked: A (user, 2026-11-17), and B for trains in a second round the same day ("yard drop for trains is
  realistic"). The rules for trains are under Yard drop for trains below.
- Build after steps 2 and 3 of industry orders are in, with the hours classes of each industry type brought forward
  from the shifts step.

## The rules to build (mine, 2026-11-17)

The user was away, so each rule below is my default inside direction A, marked (default) where the user may want
another.

- Hours by class, read from the shift badges through `PeepIndustryHoursOf` ([industry-shifts.md](industry-shifts.md)):
  - Round the clock: any hour.
  - Two shifts: 06:00 to 22:00.
  - Day, stores included: 06:00 to 18:00 (default). The early hour lets the morning truck unload before the shop
    opens, and no town gets a night delivery.
  - A store with night staff takes deliveries at any hour: the city hospital (user, 2026-12-03, "for the hospitals
    let's say any hour"), and the police and fire stations by the same rule, which is our pick.
- Houses and transfers have no hours. A stop whose houses take the cargo, a transfer and loading work at any hour.
- A shut door works as a full buyer's closed intake does: the industry refuses its inputs, freight stays aboard, and the
  buyer still counts as a taker for linked production and for the call.
- The wait. A vehicle that keeps freight at a stop because of the hour, not for want of room, stays at that stop until
  the door opens, then unloads and goes on. This holds at any stop of its orders, not only a terminus (default). A
  vehicle whose freight another open taker at the stop can take unloads that part as today.
- The call. A departure runs for a cargo only when some stop it can get off at is open at the time the vehicle would
  get there, by the line's measured run time, or at once when no time is measured yet. The day without a run rule
  never sends a vehicle to a shut door.
- What the player sees: the vehicle's status reads "Waiting, dairy opens 06:00", and the industry window names the
  receiving hours in one short line.
- No save change is planned. The door follows the clock and the badge, and the wait follows the kept freight count.

## Built (2026-11-17)

- jgrpp 89535d3e68 to aa49b0c25c, 5 commits on top of industry shifts, whose badges give the hours. Built as the
  rules above, in [../receiving-hours.md](../receiving-hours.md). No save change.
- Choices made in the build, each the simplest:
  - The call's arrival is the held departure, or now when later, plus the measured run to the stop. Timetabled
    travel times are not read, and a line with no measured leg asks with the present time.
  - A stop counts as somewhere when a taker with room is open on arrival. Takers shut on arrival never count, so a
    run waits for the hour even when another stop of the line would be open later on the same run.
  - Mid-run, the wait moves the departure time on, as a train's wait for the track does, so the measured leg leaves
    it out. A vehicle late from a long wait claims at its terminus as any late vehicle does.
  - At the terminus whose departure it holds, a vehicle waiting at a door stays in each departure that comes due.
  - Of several vehicles at one shut door, the first to arrive holds the door's room. A later one keeps only what is
    left and is refused past it. Two stops near one buyer do not share that count, so there the second to unload
    at opening can be turned away after its wait, as at a full buyer.
  - Freight a shut taker has room for keeps its destination. Past that room it is refused as at a full buyer, and
    so is freight still bound for the stop when the vehicle leaves it.
  - The wait counts as lateness, not as time at the stop, so automated timetables never learn it.
  - The status text keeps the grey of the other waiting states.
- Tested on the standing save: a truck of medical supplies waited at a day clinic from 20:50 to 06:00 and unloaded
  at opening, across a save and reload. A departure that would reach the clinic after 18:00 stayed in, and the
  line's measured leg stayed 125 minutes. Over 6 months the freight AI's money and the deliveries stayed within the
  noise of the build without hours, and the peeps time against stock JGR did not rise.
- Two trucks at one shut clinic with room for 5: the first waited with its 5, the second saw no room and drove on,
  and the first unloaded at 06:00.
- `regress.sh` at 4 months on the merged aa49b0c25c: server and client match over 310 s, play and reload pass, bench
  19.5 s against stock 11.1 s on a loaded PC, the ratio of the build without hours.

## The wait costs nothing (user, 2026-12-17)

- A truck at a shut door pays no running cost and takes no wear for the wait, as in a depot: the driver sleeps in
  the cab. It is charged again once the door opens and it unloads, or once it drives off. Waiting for any other
  reason (loading, a full buyer, a timetable, traffic) costs as before.
- Raised by a truck that stood at a shop's shut door from 19:11 to 05:51 for about EUR 150 a night.

## Yard drop for trains (user, 2026-11-17)

- A train sets its freight out in the plant's yard at any hour and never waits at a shut door. A siding holds
  wagons unattended, where a truck of pallets needs someone to sign. Trucks keep waiting.
- My defaults inside that pick:
  - Ships and aircraft set freight out at any hour too, on the quay or the apron (user, 2026-12-03). They waited
    at a shut door at first, and one waiting ship or plane held a port's only berth or stand all night, so every
    other line there lay at anchor or circled. Only trucks wait now.
  - The freight counts in the plant's stock at once (default). No separate yard stock that the plant takes in at
    opening, so nothing is saved and the industry window needs no new figure.
  - A truck already waiting at the door keeps its place (default): a train's room at a shut plant is what the plant
    has free less what the waiting vehicles hold for it. Past that the train is refused as at a full buyer.
  - The call no longer keeps a train's departure in for a shut door.
  - The industry window says "Takes deliveries by road 06:00 to 18:00, at any hour by rail, sea or air".
- Tested on the standing save with a train line laid by the department store (day, 06:00 to 18:00):
  - A train that started at 19:00 with 27 household goods had them in the store's stock by 19:20 and did not wait.
  - A truck with 260 clothes reached the shut store first and waited, holding its room of 153. A train with 275
    clothes came after and the store took none of them all night. At 06:00 the truck unloaded its 153.
  - A train stopped part way through its drop, with 103 of 153 set down and 50 still staged, left no door room: a
    truck that reached the shut store after it held nothing, drove on, and the train later set down the rest.
- jgrpp 51b9920cbc, nothing saved. `regress.sh` at 4 months on it: server and client match over 310 s, play and
  reload pass, bench 8.47 s against stock 3.60 s.

## Road vehicles and the yard drop in real life (asked 2026-11-17)

- Real, where the buyer has somewhere to leave the load unattended: a semi drops its trailer in the yard and takes
  an empty one, a swap body is set down on its legs, a tanker fills a petrol station's tank or a feed truck a farm
  silo at night, and some supermarkets give drivers a key to a delivery lock.
- Not real for a rigid truck of pallets at a plain door: someone must sign for the goods. The driver waits, paid by
  a waiting charge after about 2 free hours, or a round with several drops skips the stop and brings the goods back
  to the depot for another day.
- A later option, not agreed: a stop with a yard takes freight at any hour, a plain stop makes vehicles wait.

## The other gaps from that round

- Perishables: milk, fish and the like run a departure with any load. Small, proposed as a rule on step 3.
- A fee for a train path booked and not used: I advise against, since free spare times are what make freight low on
  fiddling.
- Trucks free to serve any route of their depot: a large design of its own, not started.
