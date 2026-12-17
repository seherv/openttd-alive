# Walkers on the map and the peep window

Decided early as a cosmetic layer drawn on each client, never synced (decided.md). Shaped and agreed 2026-10-29 (user),
as the "real life for peeps" half of the prototype. Peeps already path everywhere, so this draws what the sim already
computes.

## Decided (user, 2026-10-29)

- A walk shows as a small figure moving along its walk zone's way: house to stop, stop to work, stop to shop and back.
  Riding peeps are never drawn. Peeps cross only at crosswalks, as the walk rules say.
- Every walk in view, at normal zoom and closer and at 2x out, and one standing figure per peep waiting at a bus stop
  (user, 2026-10-29: "for a town of 5000 we probably want to see 500 of them, even if they overlap, just like in rct").
  Figures may overlap, and each is a real peep. Past 2x out nothing is drawn. The per-screen cap setting is only a
  safety valve, set so it never bites on a 1920x1200 view.
- Drawn by day and by night alike (user), no lamp rule.
- Look: one code-drawn 1x figure of about 4 by 8 pixels, 8 directions, a 4-frame walk, two or three clothing colours.
  No art pass.
- What the player notices: a crowd at a stop before the bus, a flow to the station at 7 and back at 17, shoppers around
  stores midday, empty streets at night.
- Client only, never saved. A setting turns it off and caps walkers per screen.
- Cost is the hard constraint on a 1024 map: the client samples from per-town lists of live walks the tick already keeps,
  once a second, never walking every peep per frame.

## Peep window (user, 2026-10-29: "being able to peek into some of their lives")

- A click on a drawn figure opens the peep's window. The picture, route and list are in
  [people-follow.md](../ui/people-follow.md). The window reads game state, so it is the same on every client.
  Content: name, home and town, workplace, what they do this minute and where they walk to, the next ride with its
  changes, today's plan, the week's misses and strandings by company, mood, family town and last visit.
- Follow tracks the peep across walks and rides, the main view jumping to their vehicle when they board. Clicking a
  stop or vehicle in the window scrolls there, like the town window rows.
- Names are generated per peep from the town name set's language, from the peep index and the game seed, so they
  never change and need no save change.

Build: step 1 the walk lists, sampling, figure and draw with the setting. Step 2 the click, the window and follow.

## Step 3, more walks (user, 2026-10-30)

- Few walkers is the sim, not the drawing. On `ai4sets.sav` town 17 (3,820 people): 26 on foot at 6:06, 56 at 7:02, 83
  at 8:19, 36 at 9:11, 36 at noon, and 85 figures drawn for the 83. Departures were flat from 6:00 to 9:00, a walk to
  work takes 5 to 10 minutes, and every peep was a working adult.
- The user wants walkers "as real as possible". The 500 per 5,000 figure was a worry about being swamped, not a target.
- Rush hour: most leave for work between 7:00 and 8:15, a few earlier and later, and most head home between 16:00 and
  17:30. Night shifts keep their windows.
- Four walk trips, all for the prototype:
  - Strolls and dog walks: peeps at home walk round the block or to a park and back, mostly late afternoon and evening.
    A park in walk lifts mood.
  - Lunch breaks: today's lunch (`EatLunch`) is eaten on the spot. It becomes a walk from work to the café, restaurant
    or shop and back, so town centres fill at noon.
  - Corner shop: short shopping trips to the nearest store go on foot through the day.
  - School runs: kids walk to school at 8 and home at 15, often with a parent. Kids come from
    [peep-ages.md](peep-ages.md).
- Also in this step: a waiting crowd stands as a loose cluster rather than a ribbon, follow keeps working off a bus, and
  the window names the vehicle the peep boarded.

## Step 5, terraces and big crowds (user, 2026-11-01)

- Terraces, before the prototype: a peep eating or drinking at a café, restaurant or village shop (breakfast, tapas,
  lunch) sits at the building's terrace tables as a seated figure, as many as there are seats. Bar culture should show
  at a glance, not only the walk there.
- Big crowds spill onto open ground: once a stop's pavement places are full, the rest stand on a square, grass or car
  park beside the stop, rather than a band running down the road. The user picked this over keeping the band.
- The café gets terrace tables too, from new Gemini art, so guests sit at every eatery (user, 2026-11-01). The
  restaurant needs none, since its tile 1 seats 6 and `restaurant_0` is its building tile.

## Built

- Lists: `Walk()` and `BeginRide()` note each walk into per-town lists in `peep_walker.cpp`, only while this client draws
  (setting on, a normal game, a video driver with a screen, so never on a dedicated server or a headless run). Nothing
  is saved or synced, `ClearPeeps` empties them, and a listed walk counts only while its peep still walks with that end
  tick.
- Drawn: once a second, or on a zoom change or a jump of a quarter view, every listed walk whose figure falls in the
  main view, at normal zoom, zoomed in and at 2x out, up to `gui.max_walkers` (default 6,000). Figures already drawn
  stay drawn.
- Way: a stop walk follows its walk zone's way (`TraceWalkZoneWay`), a place walk a parent trace through the
  `WalkPlaceHalves` search. The figure moves by halves along that way over the walk's time and stands on the way
  itself, so it crosses where the walk graph does, at crosswalks, and is hidden inside buildings. Bridges take the
  bridge's height.
- Pavement: the town road art paves 0 to 3 units in from each tile edge (`ROAD_FROM` in
  `tools/roadset/junction_sprites.py`), so on a road tile, a level crossing or a road stop's pavement side a way point
  sits 2 units in from the edges it runs along. Along a road a figure keeps to its kerb, at a junction it takes the
  corner, and it crosses only where the walk graph joins the halves. Building tiles keep the middle.
- Stop crowds: one standing figure per peep waiting at a bus stop, found from the ledger (`PeepsWaitingAt`), on the
  same band beside the stop, then along the kerb to either side over road tiles that run the same way, skipping side
  road mouths. Kerb spots lie 2 units apart and each holds three places of a square two units along and two across
  the pavement, one left out by the spot's hash, filled nearest the stop first. A figure keeps its place while it
  waits, so a boarding moves nobody. Peeps past the last place are not drawn, since they would stand exactly on
  another.
- Figure: `walkers.grf` in the baseset, written by `tools/walkers/walker_sprites.py`, 8 directions by 4 frames, the
  shirt on the 1CC ramp and the trousers on the 2CC ramp, both picked per peep from the brighter ramps. A walking
  frame's bottom row sits just above the walker's point (`yoffs` is minus the height), so feet stay off the far kerb
  stone. Seated views keep their chair legs on the point, where the terrace seats were placed.
- Click and window: a click on a figure at 2x out or closer opens `PeepWindow` (`peep_view.cpp`), client side: the live
  picture, the trip step by step, then Home, Works, Mood and Family ([people-follow.md](../ui/people-follow.md)). Place
  names are links that scroll the main view. Follow keeps the main view on the figure, the vehicle aboard or the stop
  waited at, and ends when the window closes or the player scrolls.
- Names: `PeepName` (`peep_names.cpp`) hashes the peep index with the game's generation seed into a given name and a
  surname from the town name generator's language, 18 sets. Spanish (32 names per sex, 64 surnames, from Spain's most
  common, user 2026-11-12) and Catalan give two different surnames. Silly and NewGRF town names take a continental
  mix. A reused peep slot repeats its name.
- Cost on `ai4sets.sav` over town 17 (3,820 residents, the save's largest) at 1920x1200 and normal zoom: a full redraw
  takes 1.57 ms without walkers and 1.63 ms with its 88 figures. `peeps_walkers bench` measures it.
- Counts in town 17: at 07:30, 61 walking and 1 waiting, 58 figures in view; at 12:16, 37 walking and 20 waiting. The
  busiest stop (station 164, Dreningworth) held 175 waiting peeps at 07:28, all drawn, and 218 at noon. `peeps_walkers list` names each figure's
  ground, and none stood on the carriageway at either time, at normal zoom or 2x in.
- Shots in `art/walkers/`: morning and night at normal zoom and 2x in, `peep_window.png`, `stop_crowd.png` (station 164
  at 2x in) and `kerb_noon_in.png`.

Open after step 2:
- Mood and Family show what the peep record holds: no week's misses by company and no last visit, which would need a
  saved per-peep log. Today shows the next event only, since no day plan exists.
- At normal zoom a town of 5,000 shows about 60 figures in the morning, not 500, since that many walk at once. Zoomed
  in they read clearly. A crowd of 200 reads as a coloured ribbon along both kerbs.
- Only the main view draws. Other viewports show the main view's figures where they overlap.
- A click on a crowd standing on a stop's pavement opens a peep window, not the station's. The station sign still
  opens it.
- Follow jumped to the bus on boarding, but in 12 game hours aboard the alighting never came, and the guessed vehicle
  moved between two buses of the same trip, which the ledger order cannot tell apart.

## Built in step 3

- Rush hour (`RushMinute` in `peep_trip.cpp`): a day worker leaves between 7:00 and 8:15 three times in four, between
  6:00 and 7:00 about one time in seven, else between 8:15 and 9:00. A day shift is 8 hours and a break of 45 to 75
  minutes, so the rush heads home between 15:45 and 17:30. Night shifts keep their windows.
- Town 17 on foot before and after steps 1 to 3: 6:10 43 and 27, 7:30 55 and 79, 8:00 58 and 80, the next morning
  7:40 69 and 112 and 8:10 80 and 110, 16:40 58 and 112, 17:10 74 and 91, 19:10 46 and 79. Waiting at stops 15 and 25.
- Lunch breaks walk (`EatLunch`, the `Lunch` purpose): a day worker due lunch walks to the nearest stocked café,
  restaurant or village shop in walk of the job, sits 15 to 35 minutes and walks back. One working at such a place
  eats there. With none in walk it brings lunch from home, and with one in walk but none stocked the meal misses. A job
  lost while out sends the worker home. Lunch stays rare: 1 shift in 3, for residents above the town's founding size
  only, so the fed test's month 4 had 15 walked out of 268 lunches and noon shows no crowd.
- Strolls and dog walks (`PlanStroll`, `GoStroll`, the `Stroll` purpose): a peep at home strolls 1 day in 4 (MiD 2023,
  a walk for its own sake about once in 4 days), to the nearest of the 4 nearest parks, fountains or statues in walk,
  else round the block to a building in walk and straight back. Workers go 17:30 to 21:00 (night workers 14:00 to
  17:00), others 15:00 to 20:00. A dog owner (`PeepHasDog`, about 1 peep in 9: FEDIAF 2025, Eurostat 2023) walks every
  day, also 7:00 to 9:30 when without a job. A park stay of 10 to 30 minutes adds 2 happiness. The window says "Out
  for a walk" or "Walking the dog".
- Cost of steps 1 to 3 on the play test, months 2 to 4: walks on foot a month 1.46M to 2.08M (+43%), peep tick 35 to
  64 us average (peaks unchanged, about 2 ms), most of it strolls. `FindWalkPark` scans every tile in walk of home; a
  park index like the workplace blocks would cut it. Walker redraw stayed within noise at up to 99 figures.
  Employment and crew fill held (69,566 and 69,571 employed, 15,954 and 15,945 industry jobs held).
- School runs ([peep-ages.md](peep-ages.md) Built): kids walk to school from 7:30 to 7:55 and home from 15:00 to 15:20.
  On a save rebuilt with ages, town 17 (5,981 people) on foot without and with ages: 7:56 165 and 254, the next morning
  7:37 177 and 262, 15:23 83 and 180, 12:27 46 and 44. Nights are quieter (23:05 103 and 85, 4:30 22 and 6), since
  only adults are night owls now.
- Shots `art/walkers/step3_morning.png` (8:07) and `step3_noon.png` (12:27) show town 17 at normal zoom.

## Built in step 4

- Stop crowds stand loose: each kerb spot leaves one of its four places empty, the fill order slips by up to 6 units
  per spot so the crowd's far edge is ragged, and 1 figure in 4 looks along the road for the bus. The pavement has only
  2 whole units outside the carriageway on the high side, so a crowd stays 2 figures deep. At station 136 (165
  waiting) `peeps_walkers list` put 173 figures on pavement and none on the carriageway.
- Follow off a bus: `FindPeepHolder` keeps the vehicle it showed while that vehicle still carries riders of the
  peep's trip, and a peep last seen waiting goes to the trip's vehicle loading at that station. The window's Now row
  names the vehicle ("Riding PASS Pradingtown to Meburg #102"). A followed peep at station 136 waited 64 samples, rode
  one bus for all 34 samples aboard and was followed home.
- Tick cost: parks and eateries sit in block indexes (`park_blocks`, `eatery_blocks`), so a stroll or a meal reads a
  few blocks instead of every tile in walk. On the aged save the peep tick fell from 60.0, 55.9, 55.2 and 66.1 us to
  37.6, 36.3, 38.2 and 42.7 us over 4 months with the same trips.
- Bar culture and school rides: [peep-ages.md](peep-ages.md).
- Shots in `art/walkers/` at 2x in: `step4_breakfast.png` (town 17's restaurant at 295,555 at 8:56, the aged save),
  `step4_stop_crowd.png` (station 164 at 8:43 with 174 waiting, the standing save, since no stop in the aged save has
  riders). `step4_tapas.png` is town 17 at normal zoom.
- Open: a lay-by stop's bay cuts the kerb to its tile edge, so a crowd on the stop tile stands on the bay floor where
  a loading bus is drawn. The ledger cannot tell which rider changed buses at a transfer, so follow can still move to
  the transfer station and then to the bus that boards there.

## Built in step 5

- Terraces: `ArriveForLunch` and `SitAtBar` note each meal (`NoteWalkerSit`, client only, never saved), and each
  sample poses the meal's peeps at the eatery: seated figures on the terrace chairs of the store tile's art, then up
  to 12 standing in a loose group on the pavement of the first road beside the eatery. Seated figures are child
  sprites of the store tile (`DrawWalkerSeats` from `DrawTile_Industry`), so they sort with the building and never
  draw over what stands in front. A click on one opens the peep window. Seats exist in `restaurant_1` (3 parasol
  tables, 6 chairs), `village_shop_0` (1 table, 3 chairs) and `cafe_0`. `restaurant_0` draws no tables, so its
  guests stand by the entrance.
- Café terrace: `cafe_0` has its own Gemini art (`art/store_cafe/`, the `store_cafe` scene in
  `tools/industrysets/stores.py`, the SHOPS diner cell left unused), a white café at the back of the tile and 3
  parasol tables on a paved terrace in front, with 7 seats: one in front of each table, one at each table's left
  and one at the last table's right. Seats behind a table or under a neighbour's parasol are left out, since a
  seated figure draws over the tile's art.
- Crowd ground: once the kerb by a stop is full, a crowd stands on open ground within 2 tiles of a stop tile (grass,
  rough land, trees on either, a footpath, a park, fountain or statue square), then along the kerb as before. A tile 2
  out counts only past ground or a road, never past a house, and a bay stop takes no ground behind the bay. Ground
  places lie on a 2-unit grid, one in four left out, nearest the stop first with a ragged slip, facing the stop.
- A still figure keeps its world point while its place still offers it, so a house built on the ground or a new stop
  moves nobody else, and each point holds one figure per sample across stations and eateries.
- Cost: `peeps_walkers bench`, 60 redraws at 1920x1200 with figures and without: 2.55 against 2.79 ms at the
  breakfast terrace, 2.38 against 2.50 ms at station 164's crowd (210 figures), within noise of step 4's 2.30 against
  2.76 ms.
- Shots in `art/walkers/` at 2x in: `step5_terrace.png` (town 17's restaurant at 295,555 at 8:56, the aged save, fed
  with `peeps_feed`, since no line stocks its eateries), `step5_crowd.png` (station 164 at 8:37 with
  191 waiting: 55 on the pavement, 151 on the ground, none on the carriageway, the ground ones in the park and
  round the fountain across the junction) and `step5_cafe.png` (town 17's café at 295,557 at 9:35, the aged save, fed).
- Test saves need `peeps_feed` before any meal shows, since a meal needs stock. Figures on a tree tile or a wooded
  park stand under the canopy and hardly show, so at station 164 most of the ground crowd is hidden. The user kept
  tree ground (2026-11-01).
