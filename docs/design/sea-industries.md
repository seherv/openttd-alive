# Sea industries

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

Checkpoint of the 2026-11-19 discuss. Read before changing an industry on water or its jobs, or before adding one.

Opened by the user: "does it make sense to make these ships carry some passengers to their workplaces? like, some
ocean and fish farms said they took passengers but... how do you even take them there? separate ships? don't fishers
go to fish farms in fishing ships? and for oil rigs i don't know how it works."

## Today

- Our only industry on water is the fishing grounds (`industryset/src/firs/fishing_grounds.pnml`). It holds 12 jobs
  like any primary ([town-needs-stores-demand-model.md](town-needs-stores-demand-model.md)), and every industry tile
  accepts passengers ([industry-workers-step-a-stage-6.md](industry-workers-step-a-stage-6.md)).
- Water cuts walk zones, so nobody walks to it. Its workers come only by a line to a stop beside it, and then work
  open water with no boat. Without that line it runs on contractors at a quarter of its catch.
- There are no oil rigs. The industry set turns off the base game's industries, and oil comes from oil wells on land.
- A company ship already carries a crew of hired staff, 2 plus 1 per 100 passengers or 1,000 t
  ([peeps-drivers.md](../peeps-drivers.md)). The aircraft set has no helicopters.

## Real work at sea

- Fishing: the fishers are the boat's crew. A fishing ground is open water where fish gather, and nobody works there
  off a boat. Small boats go out for the day, trawlers stay out for days or weeks, and the catch goes ashore at a fish
  harbour.
- Fish farms: net pens in a sheltered bay or fjord, with a moored feed barge that holds the feed and a staff room.
  Workers live in town and go out each morning on the farm's own workboat from a shore base, 10 to 30 minutes away. A
  feed boat brings the feed.
- Oil and gas platforms: the crew lives aboard, working 12 hour shifts for two weeks, then spends two to four weeks
  at home. In the North Sea crews fly out by helicopter, and close to shore they go by crew boat. Supply ships bring
  food, water, pipe and fuel. The oil goes ashore by pipeline or tanker.

## Attack

- Ferrying commuters to a fishing ground copies a land rule onto water where nobody works. Since no player builds
  that ferry, it only takes three quarters of the catch away.
- A separate boat for workers is real only at fish farms and platforms, and there the operator runs it, never a
  public line.
- The real tie between people and fishing already exists in our game: the crew of the boat.

## Directions

- A, the fishers are the crew. Fishing grounds hold no jobs and take no passengers. The crew aboard a ship loading
  there counts as its workers, so more boats bring a bigger catch, with the contractor quarter as today.

  ```
  05:30  a Cape Spear Trawler leaves its harbour with a crew of 2
  06:10  moors at the fishing grounds dock and loads, 2 of the 12 jobs worked
  14:00  full, sails to the fish plant
  ```

- B, fish farms. A new industry in a sheltered bay near a town: net pens and a feed barge on the water, a shore base
  on the coast. Workers walk or ride to the shore base like any job, and a free workboat the game drives takes them
  out each morning and back at night, as company vans do. It takes grain and soy as feed and makes fish. Needs art
  and a new industry type.

  ```
  06:30  6 workers walk to the fish farm's shore base
  06:45  the farm's workboat takes them out to the pens
  07:00  feeding and net checks, the feed barge's crane swings
  16:00  the workboat brings them back
  ```

- C, offshore platforms, after water depth. Oil and gas platforms in deep water. The crew lives aboard two weeks and
  goes home for two, a new kind of stay away like family stays. Crews change by a company's helicopter line from a
  heliport, or by crew boat close to shore. Supply ships bring food and parts, and tankers take the oil. Needs
  helicopters in the aircraft set.

  ```
  day 1     12 crew fly out from the heliport, the 12 they relieve fly home
  day 1-14  day and night shifts of 12 hours, sleeping aboard
  day 15    the next crew flies out
  ```

- My pick: A now, since today every fishing ground loses three quarters of its catch to a rule that cannot work at
  sea. B after ports step 3, since its workboat and pens reuse port pieces. C after water depth, since a platform
  belongs in deep water.

## Round 2 (user, 2026-11-19)

- "i think this will need a rethink of the sea industries. holy hell this is gonna be a lot of changes, i didn't
  realize openttd was abandoning the water this badly"
- Agreed, fish farms and platforms both: "i'd get both the fish farms and the offshore platfomrs if both are realistic
  (sounds like it to me). no helicopters but we can get passenger boats there just fine, as if they were sea buses"

## Round 2 answers

- Both are real. Fish farms line the coasts of Norway, Scotland, Greece and Croatia. The North Sea and the Adriatic
  hold hundreds of oil and gas platforms.
- Correction: platforms need no depth map. They stand on the shelf in 20 to 200 m of water, the southern North Sea's
  gas platforms in 20 to 40 m, so platforms do not wait for water depth.
- Sea buses: a platform crew lives aboard for two weeks, so a crew boat never carries a daily commute. Big fields
  stagger their crews, so a few people change every day. A daily sea bus to a field then carries the few going out
  and brings back those going home. A line serving several platforms fills the sea bus.

  ```
  stays, my pick                               daily commute
  07:00  4 crew board at the port              06:00  30 crew board at the port
  09:00  the sea bus reaches the platform      08:00  at the platform, shift starts
         4 board for home                      18:00  shift ends, 30 board for home
  11:00  back in port                          20:00  back in port, the same each day
  ```

  The daily commute needs no new peep state. Nobody rides two hours to sea and back each day, though. A stay can
  reuse the way a hotel guest holds a bed. The bunk aboard is the peep's base for two weeks
  ([peeps-towns.md](../peeps-towns.md)).
- Supplies: supply ships bring food and fuel (Round 8). If no food arrives, the crew cannot stay. The platform then runs on
  contractors.
- More of Europe's sea in 2020, for the rethink:
  - Offshore wind farms: rows of turbines in shallow sea, North Sea and Baltic. Technicians go out each morning on crew
    boats from a service port and step across onto a turbine, the closest thing to a real sea bus. A wind farm would
    power towns instead of coal ([peeps-industry.md](../peeps-industry.md) Power).

    ```
    07:00  12 technicians board the crew boat at the service port
    08:15  2 step across onto turbine 14, the boat goes on to the next
    16:00  picked up again, back in port by 17:30
    ```

  - Sand dredging: dredgers suck sand off sand banks on the seabed, as in the North Sea. It works like a fishing ground,
    with the dredger's crew as its workers. The sand goes to glass works.

## Round 3 (user, 2026-11-19)

- Supplies liked: "i like your angle about taking supplies to them, i really really like it."
- "i didn't realize it was that slow to get there. well honestly in this map it probably isnt that slow given the new
  pace and the size of it... so maybe it doesn't actually take two hours? not sure. if its a real number then sure,
  two week stays are fine"

## Ride time on our map

- Real: platforms stand 30 to 250 km out, 1 to 6 hours by crew boat. Forties is 177 km from Aberdeen.
- Ours: a ferry covers a tile in 32.7 ticks, as measured by the ship pace test
  ([longer-peep-day.md](longer-peep-day.md)). A peep minute is 30 ticks, so a tile takes about a minute. A platform 20
  to 60 tiles out is 20 minutes to an hour away. By hovercraft it is under half that.
- The map shrinks the sea like everything else. The game's speed scale counts 310 m a tile, so a 1024 map is 317 km
  across. Forties would sit 570 tiles out.
- So the two hours is real, but not on our map. With stays, people live at sea for two weeks, so the food a platform
  needs matters. A daily commute fills the sea bus with two full runs a day for the day and night crews, as at a real
  wind farm.
- My pick: stays. The short ride comes from the map scale, and the supplies need people living aboard.

## Round 4 (user, 2026-11-19)

- Stays agreed: "oh and yeah make them live two weeks at the sea".
- Fishing grounds A agreed: "yes i think fishing boat crews should be the workers, and they'd get hired normally as any
  other job already does". Read as crews hired the way company crews are today, with no new hiring for the grounds.
- Sand dredging agreed: "sand dredging makes sense".
- "can we use wind farms at all? maybe to power islands?"

## Wind farms

Dropped in Round 8.

- Power today: every resident burns coal at a power station within 128 tiles, counted straight across land or water
  ([town-power-coverage.md](town-power-coverage.md)). An island near a coast draws from a mainland station as if by a
  sea cable. Map generation gives towns with none in reach a coal power station, on an island when that covers the most
  of them. A town founded later draws from the nearest at any distance. No island lacks power, so a wind farm changes
  what powers an island, not whether it has power.
- Real islands: Mallorca draws power from the Spanish mainland by a sea cable laid in 2012. The Canaries and most
  Greek islands burn oil shipped in. On El Hierro a wind farm with pumped water storage met about half the island's
  power in its best years. Samsø in Denmark makes more power from wind than it uses.
- Wind is uneven. A turbine makes 25 to 50% of its full output over a year. An island on wind keeps another plant for
  calm days.
- Attack: coal moves to make power. A wind farm powers towns with nothing to haul in, so it removes a coal run. On the
  mainland that only removes work. On an island, where coal is hardest to bring, it swaps a coal ship for a crew boat
  and a parts run.

Wind farm directions:

- A, island wind beside coal. Map generation puts a wind farm in shallow sea off islands with towns. Towns in a short
  reach take its power first and burn coal for the rest. Each day the game draws a wind strength that sets the farm's
  share. Technicians go out each morning by crew boat from the island's port. Goods come by supply ship as spare parts.
  A turbine breaks now and then and stays stopped until technicians fix it with parts.

  ```
  Mon  strong wind     Isla Mayor takes 80% of its power from the wind farm, 20% from coal
  Tue  calm            15% from wind, the island's power station burns the rest, the coal ship runs
  Wed  a gearbox fails, no parts on the farm, 7 of 8 turbines turning
  Thu  the supply ship brings parts, the technicians fix it
  ```

- B, wind off every coast. The same farm off mainland coasts too. New farms come as the years pass, the way Europe
  closes coal plants through the 2030s, and coal mines lose buyers over the decades. A sketch of how it could run:

  ```
  2020  2 wind farms, coal powers 95% of the map
  2035  14 wind farms, coal 60%
  2050  a power station closes once wind covers its towns
  ```

- C, a workplace only. The farm takes technicians and parts and powers nothing, and towns stay on coal. Simplest, but
  a power plant that powers nothing feels false to the player.
- My pick: A. It puts wind where coal is hardest to bring and keeps coal as the mainland's power haul. B can follow
  once A plays well.

The staff boats thread (Round 5, Staff boats, Round 6, Staff boats whose, Crew boats) is in
[sea-staff-boats.md](sea-staff-boats.md).

## Round 7 (user, 2026-11-19)

- "but we don't buy vans, they are magic and infinite. why would crew boats be different (or am i misunderstanding)".
  Staff boats B agreed, with crew boats free as vans are, see [sea-staff-boats.md](sea-staff-boats.md) Crew boats.
- "it feels odd that wind requires maintenance but coal doesn't. we only have mechanics for vehicles right now, not for
  industries. i am not against the idea, but we gotta think carefully about what that means and if it fits in the
  current game". Breakdowns and spare parts dropped. Technicians are the farm's crew, as a power station has workers.
- "i like b, but i don't see any point in game for things to switch from coal to wind for no reason at all. it should
  have an incentive for the player". Wind B kept for every coast, with no timeline, see Wind, why switch.

## Wind, why switch

Dropped in Round 8.

- Coal powers towns today ([town-power-coverage.md](town-power-coverage.md)). In company fuel step 3, coal a company
  delivers also makes power credit for its electric vehicles, up to 500 MWh a station, past which it buys power at
  €0.12 a kWh ([company-fuel-grid-and-price.md](company-fuel-grid-and-price.md)). No farm stands at map start, and
  none comes on a timeline.
- 1, power for your fleet. A farm counts as its company's power source, like delivered coal. Its output fills that
  company's credit there, so trams and electric trains in reach charge free with no coal hauled.
- 2, power for a town you grow. A company co-funds a farm with a coastal town's council, as co-funded industries work
  ([council-sponsor-sites.md](council-sponsor-sites.md) A co-funded industry), the council paying half. The town takes
  the farm's power first and burns coal for the rest, so it grows where coal is hard to bring, an island first.
- My pick: both. Co-funded as in 2, the town takes the power first, and what is left fills the co-funding company's
  credit. Each day's wind sets the share. The town's coal plant buys less, so a coal route there earns less. Money
  check: the co-funding price leaves the game, and the credit only replaces bought power and is capped, so nothing
  prints money.

  ```
  2031  we and Puerto Sur's council co-fund 8 turbines off its coast, we pay half
  Mon   strong wind, Puerto Sur runs 80% on wind, 20% on coal, 90 MWh left over fill our credit
  Tue   calm, 15% wind, the coal train runs, nothing left over
  Wed   our coast trams charge from the credit instead of buying power
  ```

## Round 8 (user, 2026-11-19)

- Platforms, what steel does: 2, drilling that keeps output up. Then "hmm what if instead of a lot of steel to oil rigs
  we simply got fuel? ... one ship alone can provide fuel for many oil platforms", answered "fuel and food please". So
  platforms take fuel in place of steel, and the fuel keeps output up.
- "well its content i guess, but somethhing that only powers the company is odd... at least with fuel we were actually
  providing things to the towns. i'm thinking of dropping it". Wind farms dropped. Wind that powers towns takes work from
  coal haulers, and power for only the company gives towns nothing.

## Build plan

Defaults unless the user objects. Play each step before the next.

1. Fishing crews (A). Fishing grounds take no commuters or passengers. The crew of a company ship loading its catch
   counts as its workers. Its jobs equal the crews of however many boats carry its whole catch, so those boats staff
   it fully. With no boats, contractors work it at a quarter, as today.
   - Built (2026-11-19, jgrpp a3681e7423). Defaults for review: a ship's crew counts for the ground whose fresh fish it
     loads, on each day it loads there and each day it still runs on orders that load fish at that dock, so at sea
     too. A ship stopped, sold or reordered stops counting at the next midnight. A broken-down ship still counts. At a
     dock serving two grounds a ship stays with the first. Only ships count, not trucks or trains on the shore. Jobs
     are 3, one Cape Spear Trawler's crew, since one trawler carries a ground's whole catch and more boats staff it no
     better. The window reads "Workers: 3 of 3, 3 boat crew, 0 contractors", and with no boats "2 open, no boats
     working here". Grounds work by day, as before. Save version 104.
   - Fishing grounds refuse a canal basin a company digs and keep the sea, rivers and lakes (default, 2026-11-19).
     No tile of the layout can be canal, a check in industryset/src/industries.pnml.
2. Sand dredging. Sand banks in shallow sea, worked like a fishing ground by the crews of dredgers loading there. The
   sand goes to glass works. Needs a dredger in the ship set and sand bank art.
   - Built (2026-11-19, jgrpp a61f810cc8 and a26f2efa44). Crew figures carry whether boats' crews work the type, so a
     boat crew type (built on water, taking nothing, making cargo) gets its own row and never a land type's. The sand
     bank has 4 jobs, one Zeeland Hopper Dredger's crew (default). It is a 2x2 shoal with a south cardinal buoy and
     its own dock. It stands in a 6x6 patch of open sea within 16 tiles of land (default), placed like fishing grounds
     at the same weights (default), and makes sand for glass works. The dredger carries 2,000 t of sand only, a 1,500
     m³ hopper, at 22 km/h, one tile long, slow on canals and rivers (default). Its price is 3 times and its running
     cost 1.3 times a dry ship's (default). The window shows the fishing grounds' workers line. The industry regions
     of [industries-by-region.md](industries-by-region.md) leave a type built on water to its own location check,
     since they describe land. No new save state.
3. Offshore platforms. Crews live aboard for two weeks and change by crew boat ([sea-staff-boats.md](sea-staff-boats.md)
   Crew boats). Supply ships bring food and fuel. Without food the crew cannot stay, and contractors work it. Oil leaves
   by tanker. A new industry with its own dock, one berth like the engine's oil rig ([ports.md](ports.md) step 1), and
   art. It takes supplies, so it is no boat crew type and falls into the oil wells' crew row. It needs a row of its own.
   - Built (2026-11-19, jgrpp branch `platform`). It looks like the engine's oil rig from OpenGFX and makes oil at the
     primaries' rate (default). Food is any of bread, dairy, meat and vegetables, the cargos stores sell. Each berth hires two crews from homes in reach of the crew dock of the company whose
     ship depot is nearest within 64 tiles (default). They work a 28-day rota, 14 days aboard and 14 off, berths
     staggered so a few change each day. A free crew boat sails at 09:00 from that depot to the crew dock, the platform
     and back ([peeps-vans.md](../peeps-vans.md) Crew boats). Each person aboard eats a townsperson's day of the four
     foods, about 1.15 kg, a unit at a time from the food held most (default). Each food's store holds 14 days of the
     full crew's eating and never spoils (default). With no food the crew goes home on the next boat and contractors
     work it at a quarter until food comes. Drilling burns 1 t of fuel a peep day, about 4 t a month
     (user, 2026-12-16). At 8 t it burned more fuel than its extra oil refines into, about 9,900 L against 7,500 L.
     This follows the user's "one ship alone can provide fuel for many oil platforms". It draws on a store of 14 days,
     about 17,000 L, so a small tanker's 140 kL fills the stores of eight platforms. With it the field's output rises
     0.96% a peep day to full. Without it the output falls 0.32% a peep day, about 15% a year as a North Sea field with
     no new wells (default), to half (default). Detail in [peeps-industry.md](../peeps-industry.md) Offshore platforms.
4. Fish farms, after ports step 3, since the workboat and pens reuse port pieces.
   - Built (2026-11-20, jgrpp 7efb927aa7 to 578224c45d). Net pens and a moored feed barge on two water tiles, a shore base on
     the coast, and the farm's own dock, two oil rig tiles as at the sand bank (default). Grain is the feed
     (default), or slop ([slop.md](slop.md)). It stands at map start and can be funded (default), on sea or lake water
     within 40 tiles of a town, sheltered by land within 4 tiles on a second side besides the base's and a line of open water
     from the base to the pens (default). It has 6 jobs, from a Norwegian salmon site harvesting about 1,100 t a
     year with 5 to 8 on site (default). The crew is hired at the shore base and commutes daily. The farm's own
     workboat, the Hitra Fish Farm Workboat (a 15 m catamaran with a deck crane, 12 seats, 10 knots, never sold),
     takes them out at 06:45, waits for late crew until 07:30, fetches them at 15:45 and brings them in at 16:00
     (default). A crew still out at 20:00 comes in by a standby vessel (default). The workboat belongs to no
     company, costs nothing, shows in no list, is painted red and white like the feed barge (default), and moors
     only on the farm station's docking tile nearest its sign at the pens. With no water way from the base to the
     pens, contractors work it at a quarter. Crew sent home from the pens count as brought back. Art from Seedream
     with no Gemini refine, 0.11 USD. Save version 110. Detail in [peeps-industry.md](../peeps-industry.md) Fish
     farms and [peeps-vans.md](../peeps-vans.md) Fish farm workboats.
