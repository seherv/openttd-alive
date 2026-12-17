# Vehicle sets: vehicleset, trainset, shipset, aircraftset

Shared build rules are in [sets.md](sets.md).

## vehicleset/
- Road vehicles and trams, grfid `OAI\04`, GPL v2 (DESIGN.md Vehicle set). `tools/road_vehicles.py` writes
  `src/road_vehicles.pnml`, `lang/english.lng` and `build/purchase.png`. It reads figures from
  `tools/vehiclesets/figures.py`, lengths from `vehicles.LENGTHS`, sprites from each art folder's `sprites.json` (an
  option folder such as `big_bus/modern` names its sheet after its last part), cargo units from `cargos.pnml` and base
  prices from jgrpp's `pricebase.h`, and asserts each default load equals its figure. `BIG_BUS_ART` and `COACH_ART` name
  the big bus's and the coach's picked option, so a new pick is one line.
- Money: cost and running factors step by a 256th of the base price. The running step is £2.75 a year times 28, since
  the purchase list shows a calendar year at day length 28. The engine charges running on the front part alone and the
  purchase list shows only the front's weight, so the front carries the whole vehicle's running cost and empty weight.
  Both are byte properties: a front dearer than factor 255 (about £42,500) or heavier than 63.75 t also returns its
  value from the graphics block's `cost_factor` or `weight` callback (quarter tonnes), which carries 15 bits.
- Fuel: each powered figure's `Burn` becomes a `peeps_fuel/<kind>/<tenths>` badge, and every set's running factor is
  the figures' running less a typical year's fuel (`figures.set_running`, [peeps-fuel.md](peeps-fuel.md) Sets).
- Reach: each front item carries a `peeps_reach/<N>/<NE>/.../<NW>` badge, the hundredths of a unit its drawn front
  reaches ahead of its point per heading in the game's Direction order (`front_reach.reach_badge`, from the art's 1x
  sheet), on the ground: facing N it is the sprite top less the body's height, read off the NE and NW views
  (`front_up_height`), not the roof. Lit arms hold it by ([road-lights-code.md](road-lights-code.md) `FrontReach`).
  The set's make reruns the generator on any art change, so the badge never lags the art, and the lit scenes' `overbar`
  fails if it does.
- Capacity is a byte. A load over 255, or a refit the multipliers' ratio gets wrong (a van's mail against its medicine),
  comes from a `cargo_capacity` switch. A `loading_speed` switch keeps a full load at 5 slices.
- Semis are articulated: the tractor (capacity 0) plus `NO_CLIMATE` trailer items only the articulated callback builds.
  The purchase list draws only the front, so a semi shows `build/purchase.png`. Articulated vehicles use drive-through
  stops only.
- The grocery truck and multi-temperature reefer split the four foods by `figures.grocery_split`: the drawn part carries
  bread, 3 eighths shorter than its art, and three hidden one-eighth parts carry the rest. A shortened part's turn views
  move forward (`world_views`), since the engine draws them back by half the shortening.
- Windows draw the W view with no shift, chosen by a switch on `extra_callback_info1 & 0xFF` (0 on the map). A window
  gets `<art>_gui_set` with the turn shift taken off, or a shortened part's front shows clipped.
- Trams: art cut from Road Hog 1.4.1 into `art/trams` by `tools/road_hog_trams.py <checkout>` (the checkout's pipeline
  is in its docstring), which keeps Road Hog's licence and credits there. Trams set `ROADVEH_FLAG_TRAM` and
  `ROADVEH_FLAG_2CC`, since Road Hog paints its second company colour (80 to 87). A freight tram is one purchase entry
  per kind and car count, 1 to 4 cars of Road Hog's front car at half a tile, whose trailing cars share one item per
  kind; the grocery car's three hidden food parts are shared the same way. `pnml()` writes each shared item once. A
  multi-car tram's list picture shows every car, set left of its origin when longer than the 98 pixels the list's image
  column reaches right (`LIST_EXTEND_PX`).
- Item IDs (`IDS`) stay fixed for saves: fronts from 0, parts from 100, the big bus 16, the coach 17 and the electric
  bus 19 ([design/electric-bus.md](design/electric-bus.md)), tram fronts from 20 and tram parts from 120, 18 the crew
  minibus of company vans ([peeps-vans.md](peeps-vans.md)) and 51 to 55 the private cars
  ([peeps-cars.md](peeps-cars.md)), all `NO_CLIMATE` and found by the game through their IDs.
  `disable_item` hides the base game's road vehicles (0 to 87)
  first, so each of our fronts must set `climates_available` after it. Every sold front is `ALL_CLIMATES` from `date(0,
  1, 1)` and never expires. A front no longer sold stays in `retired()` with `NO_CLIMATE`, so saves that run it load:
  item 0, the city bus. Cargo ages 28 times slower than the base game's.
- `PRIVATE_CARS` writes the five cars peeps drive, from `art/private_cars/town` and `family`. The whole body is in
  company colour slots, so the game's nine car paints recolour it ([peeps-cars.md](peeps-cars.md) On the road).
- The buy list's classic sort is `LIST_ORDER`, emitted as the set's `sort()`, apart from the item IDs: city buses, the
  coach, the parcel van, light trucks, semis, and the trams passenger, mail, then freight. Light trucks, semis and
  freight trams share one cargo order. A new sold front takes its place there.
- A law that ends a model's sale in a year is `Figure.off_sale`, written as a `peeps_off_sale/<year>` badge beside the
  fuel badge (`figures.item_badges`). The game takes it off sale that year whatever the expiry settings: the big bus
  in 2035 ([design/electric-bus.md](design/electric-bus.md) Off sale in 2035).

## trainset/
- Trains, grfid `OAI\05`, GPL v2 or later like its art (DESIGN.md Vehicle set). `tools/trains.py` writes
  `src/trains.pnml` and `lang/english.lng` from figures.py, with base prices, capacities and refit lists from
  `vehicleset/tools/road_vehicles.py`. `tools/cut_trains.py <2cc 3.1 checkout> <OpenGFX+ Trains 0.3.0 checkout>` cuts
  every look into `art/trains` at the source sets' own boxes and offsets, with their licence and credits. A Windows
  palette sheet goes through OpenTTD's Windows to DOS map, as nmlc maps it.
- Money: the set's own `basecost` shifts apply only to its items, so a locomotive steps £2,679 and a wagon £170. Wagons
  run on the steam running base, shifted to steps of about £16 a year. Cost and running factors are bytes, so a dearer
  item (the coach) also returns its factor from a callback.
- The Lint is dual headed: power and running are the whole unit's, which the engine halves per head,
  rounding the running factor down, so a unit's factor is even. Capacity and weight count per head. The rear head draws
  its own sprites through `spritenum 0xFE`, read back by `var[0xC8]`. The purchase list has no vehicle to read it from,
  so a unit has a purchase set: the front's W view and the back's E view. A unit couples only to its own kind
  (`can_attach_wagon`).
- Item IDs stay fixed for saves: engines 116 to 125 (Gravita 116, Lint 119, Taurus 121, ICE 3 123, Transrapid 124, L0
  125), wagons 130 to 138 (the mail coach 138), and the fixed trains' middle and rear parts 140 and 141 (ICE 3), 142 and
  143 (Transrapid), 144 and 145 (L0). Never reused: 117 BR 66 and 120 TRAXX, dropped before any game bought them.
- A train no longer sold stays defined with `NO_CLIMATE` (`Engine.sold`, figures.py `RETIRED_RAIL`), so a game that
  bought one keeps running it until Replace fleet moves it to a sold model: 118 BR 67 and 122 Flirt. It keeps the
  track type it was sold for, plain rail for the BR 67. Removing an item a save runs leaves a dead vehicle.
  `disable_item(FEAT_TRAINS)` hides the base game's 0 to 115 first. A locomotive carries nothing but needs a default
  cargo (PASS), or the engine disables it.
- Windows draw the W view of the map art, since 2cc's purchase pictures carry its badge and flags.
- The ICE 3, Transrapid and L0 are fixed trains, one articulated vehicle with a reversed rear cab and a composite
  purchase picture of its two cabs, since a longer picture cuts the names in the list. The front cab carries the whole train's weight,
  power, tractive effort and running cost, since the engine counts them there. The engine asks only the front vehicle
  whether to attach, so every locomotive refuses to lead a unit or a fixed train.
- The ICE 3 sells as 4 cars, half the 8-car DB 403 with half its order price and running, and couples to its own kind,
  so two sets make the real train of 434 seats.
- One track type: every engine but the maglevs runs on electrified rail, the diesels too, and the wagons keep plain
  rail, which runs under wires. The game offers a rail type only while a sold engine runs on it, so plain rail leaves
  the build menu. The maglevs run on the base game's MGLV track. The set gives electrified rail plain rail's build
  and upkeep multiplier (8, where the base game has 12), so a rail tile, a station, a bridge and a tunnel keep the
  money table's prices ([design/town-needs-money.md](design/town-needs-money.md)).
- The mail coach sets misc flag bit 5 (no default cargo multiplier), since its load step would not fit a byte.
- Grain, beans and slop ride the sand hopper with only its load recoloured by brightness: grain to 2cc's gondola grain
  load, beans to the palette's brown ramp 108 to 111, slop to its olive ramp 26 to 30. The push
  convoys match, and the other dry bulk hulls draw no load.

## shipset/
- Ships, grfid `OAI\06`, GPL v2 like its art (DESIGN.md Vehicle set). `tools/ships.py` writes `src/ships.pnml`
  and `lang/english.lng` from figures.py, with capacities and refit lists by body from
  `vehicleset/tools/road_vehicles.py`. `tools/cut_ships.py <Squid Ate FISH 2.0.3 checkout> <SHARK 3560b06 checkout>`
  cuts each pick into `art/ships` at its source's own boxes and offsets, read from `src/ships/<id>.py`, with both
  licences and the credits. SHARK (EmperorJake, GPL v2 or later) is built on FISH's templates, so its sheets cut alike.
- Item IDs 16 to 36 stay fixed for saves. `disable_item(FEAT_SHIPS)` hides the base game's 0 to 10 first.
- The Zeeland Hopper Dredger (28) is drawn for this set and not cut from FISH. Its `sprites.json` entry names its own
  sheet (`"sheet": "dredger_sprites.png"`), which `cut_ships.py` keeps on a recut. `tools/industrysets/dredger.py`
  draws and cuts it. It carries only sand, 2,000 t, so its crew of 4 works a sand bank
  ([peeps-industry.md](peeps-industry.md) Crews that work from boats).
- The Esbjerg Crew Transfer Vessel (29, `crew_boat`), a 27 m catamaran for 12 at 46 km/h, is never sold (`NO_CLIMATE`,
  outside `roster()`, which the line checks buy). The game spawns it by `OAI\06` and item 29 as a platform's crew boat.
- Items 30 (pilot boat) and 31 (tug) are claimed by ports step 4 (branch `tugs`), and 32 (the Hitra Fish Farm Workboat,
  `workboat`, never sold) is merged as a fish farm's workboat.
- The river barges ([river-barges.md](design/river-barges.md)) sail at 20 km/h. Three are cut from SHARK, the Heilbronn
  Europa Barge (33, 128 t) from its Lutschine, the Duisburg Large Motor Barge (34, 190 t) from its Schipbeek and the
  Pernis Tank Barge (35, 184,000 L) from its Volgoneft 540. `container_barge.py` draws the Nijmegen Container Barge (36,
  1,550 crates) in the Duisburg barge's boxes.
- The Ruhrort Push Convoys of 2 (37) and 4 (38) lighters carry 184 t of dry bulk a lighter at 15 and 14 km/h, 3
  tiles long, with drafts 3.5 m loaded and 1.8 m empty. Each lighter is a hold of its own, from the
  `peeps_ship_holds/<n>` badge ([ship-holds-code.md](ship-holds-code.md)). `cut_convoys.py` builds their art from
  andythenorth's Unsinkable Sam (a37a999, GPL v2), the pusher and lighters with a load drawn per hold. The next
  ship added takes 39.
- A crate ship takes its load from the river barges' load rule on the real tonnes of goods it carries, counted in
  crates of 0.1 t. The Nijmegen carries a real 208 TEU barge's 2,000 t as 1,550 crates. The Meteor carries FISH's
  100 t, a real 830 t coaster on the rule, as 1,000 crates. Price, hours and burn then follow its weight, as for every
  other ship.
- `tools/shipdepth/barges.sh <dir>` buys the four barges, refits each to every cargo it takes and runs them full to a
  dock up a 3.5 m inlet. The Europa barge sails loaded, the others leave capped part full (`barges_check.py`).
- `tools/industrysets/ship_art.py` holds the guide, draw and cut the drawn ships share. The cut tones each picture
  toward FISH's range and grains with the narrow flat test ([tools-gemini-art.md](tools-gemini-art.md)). `dredger.py`
  and `crewboat.py` each give their boxes, prompts and the FISH ship whose boxes and wake they take. Seedream drew the
  crew boat bigger than its guide, so its cut scales each view to its guide's width (`fit_views`). A ship longer than
  the default guide passes its own `Layout`, kept 16:9 since Seedream fills a 16:9 picture whatever the guide.
- `workboat.py` draws the workboat (32), a 15 m catamaran with a yellow deck crane in the Sunk Rock Ferry's boxes,
  shortened by `LENGTH_SCALE`. The game paints this ownerless boat red and white.
- `pilotboat.py` and `tug.py` draw the pilot boat (30) and the tug (31) the same way. The tug uses the ferry's boxes.
  The pilot boat, at its 17 m, uses the Harbour Point Utility Vessel's, with an orange hull and a company colour cabin.
- A ship sets misc flag bit 5 (no default cargo multiplier, which NML has no name for), so the `cargo_capacity` callback
  runs for every cargo, the purchase list's too, and a full load takes the same slices in tenths or whole units. A refit
  list needs `is_refittable`, or the engine clears it. Ships never scale refit capacity themselves.
- Money as `trainset/`: a set-local `basecost` shift, a callback for a factor over 255. A sea-only FISH hull runs at 0.7
  of its speed on canals.

## aircraftset/
- Aircraft, grfid `OAI\07`, GPL v3 like World Airliners Set (DESIGN.md Vehicle set). `tools/aircraft.py` writes
  `src/aircraft.pnml` and `lang/english.lng` from figures.py. `tools/cut_aircraft.py <WAS checkout>` cuts each pick from
  WAS's greyscale sheet, the 747 from its UPS livery (`LIVERY_747`), into `art/aircraft`, with WAS's licence, credits
  and turboprop sounds. The 747 livery's colours and the ATRs' fixed red stripe become company colours by brightness. It
  cuts five flight-state rows plus the purchase box, and WAS's range at its "normal" parameter. It fits each box to the
  art in its cell, moving the offsets so the art stays put, and aligns a view whose art jumps 4 px or more between
  flight states. A plane picks its row by `var[0xE2]` as WAS does: 15 climbing, 18 flight, 21 landing, 22 touchdown, any
  other state grounded, the holding pattern too.
- Item IDs 48 to 53 stay fixed for saves. `disable_item(FEAT_AIRCRAFT)` hides the base game's 0 to 40 first.
- Aircraft have no default cargo property, so a freighter gets the first cargo of the cargo table it refits to, and the
  generator puts goods first. The capacity callback is `passenger_capacity` in NML, and misc flag bit 5 stops the engine
  scaling it against passengers. The speed unit is 12.8 km/h, and `plane_speed` divides what scripts read.
- An airliner's mail hold is property 0x11, through callback 36 past 255 bags, with `purchase_mail_capacity`. The engine
  loads the hold at its default mail rate, never scaled, unless a `loading_speed` switch on `cargo_type_in_veh` returns
  its MAIL amount, so every airliner has one.
- Running cost is a `var[0xE2]` switch on callback 36 (`RUNNING_PHASES`), and `purchase_running_cost_factor` gives the
  purchase list the full factor.
- WAS's art paints both company colours, so the planes set the 2cc flag. WAS's own `colour_mapping: PALETTE_CC_FIRST`
  would paint every plane dark blue, so the set leaves it out.
