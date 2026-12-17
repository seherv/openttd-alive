# Water depth

Ports build plan step 5 ([ports.md](ports.md) Build plan). Read before changing water tiles, ship paths, ship loading
by draft, or the ship set's drafts. Agreed in ports.md Round 4 (user, 2026-11-19), with river barges and push convoys.
This page holds the design round of 2026-11-20.

## Cheap or full (ports.md Round 2)

- Water depth: the engine has none. A water tile is sea, canal or river, and ships differ between them only in speed
  (the sea-only hulls run at 0.7 on canals and rivers). Depth matters in real life because big sea ships stop at a
  deep-water port at a river mouth and hand their cargo to barges, trains and lorries. That is why Rotterdam and
  Antwerp exist.
  - Cheap version: sea-only hulls stay on sea water, and new barges carry the rivers. That gives the river-mouth hub
    with no world change. 8 of our 12 ships still sail rivers.
  - Full version: a depth per water tile from world generation (shallows off beaches, deep water off cliffs), a draft
    per ship, pathfinder limits, art for shallows and a dredging tool. Only this version makes some
    stretches of coast able to take a big port and others not.
  - My pick: the cheap version first, and the depth map only if coasts then all feel alike.

## Water depth explained (ports.md Round 3)

- Draft is how deep a ship sits in the water. A big bulk carrier sits about 15 m down, a river barge about 3 m. A ship
  sails only where the water is deeper than its draft, and a loaded ship sits deeper than an empty one.
- Dredging is digging out the bottom to make water deeper, done by dredger ships so big ships reach a port.
- The cheap version knows only sea and river. Every stretch of coast takes every ship, and a sea ship never enters a
  river. The full version gives the sea shallows and deeps:

  ```
  D D D D D D D D D D D D D      D deep, any ship
  D D m m m m m D D D D D D      m medium
  m m s s s s m m D D D D D      s shallow, small ships only
  s s s s s s s s m D D D D
  = = = beach = = = = = cliff      a beach shelves out far, a cliff drops straight into deep water
  ```

- What only the full version gives:
  - Good harbours are a find: a deep bay or a cliff coast near a town, as a pass is for rail.
  - Sea ships part way up a river: deep near the mouth, shallow upstream. A big ship reaches a river port some way
    inland but not the head, as at Hamburg or Antwerp.
  - A shallow port caps the load: a big ship leaves it part full, since a full one touches the bottom.
  - Your own channel: dredging a lane out to deep water opens a beach town to big ships, a big project.
  - The look: lighter water over shallows along beaches, dark blue offshore, sandbanks off river mouths.
  - Pilots get their real reason: a pilot knows the channel, so a big ship in shallow water takes one.
- Cost of the full version: depth from world generation, a depth per water tile, a draft per ship, a path check, art
  for the water shades and a dredging tool. The full version does everything the cheap one does, so building both
  means building the same rule twice.
- My pick: skip the cheap version and plan the full one as its own step after B, since depth matters only once ports
  have berths and ship sizes.

## Depth bands

| Band | Depth | Ships that sail it loaded |
|------|-------|---------------------------|
| Flats | under 3 m | the hovercraft, and over 2.5 m the small free boats and empty barges |
| Shallow | 3 to 7 m | ferries, the mail boat, barges, pilot boats, tugs, crew boats and workboats |
| Medium | 7 to 12 m | box ship, reefer, small and milk tankers, flatbed and livestock ships, the dredger |
| Deep | 12 m and more | big tanker and big bulk carrier |

A band is only how the game shows depth. The rule is a ship's draft against the metres of each tile.

## World generation (prototype, 2026-11-20)

`tools/worldgen/depth_model.py` runs the model on a `tools/worldgen/maps.sh` run (`WORLD_SAVE=1`) and writes the depth
view. Its constants are the ones to port.

A numpy prototype on a 1024 map (seed 11) shaped the model and carries over to `src/worldgen/` as is:

- A shelf runs out from every coast, then the floor drops to about 30 m. The shelf is wide off low land and in bays,
  narrow off hills and headlands, and varies along the coast by slow noise, so neighbouring towns differ.
- Bays fill with tidal flats up to the land. Elsewhere the tile off the shore keeps 3.5 m, so a ferry lands on any
  coast outside the flats.
- Sand banks rise on wide shelves, softened at their edges.
- Main rivers run 8 m within about 24 tiles of open sea and 4.5 m above that. Water above sea level (lakes, upper
  rivers) runs 3.5 m, and a lake at sea level shelves like the sea. Streams, 1 tile wide, run 2 m (a default the
  prototype lacks).
- Each river mouth scours a channel 3 tiles wide through the flats, the shortest way over water to sea as deep as the
  river. Ships follow it in.
- Result on seed 11: 2.7% of the water is flats, 14% shallow, 8.5% medium, 75% deep. 13.6% of coast tiles have medium
  water within 3 tiles, 4.5% deep water. Every coast tile has shallow water within 3 tiles.
- Built in 5a ([water-depth-code.md](../water-depth-code.md)), seed 11 then 23: flats 4.4 and 5.1%, shallow 12.5 and
  14.3%, medium 9.9 and 11.3%, deep 73.2 and 69.3%. Coast tiles with medium water within 3 tiles 12.8 and 12.2%, deep
  3.8 and 2.8%. Streams at 2 m leave their banks without shallow water, so 62 to 64% of all coast tiles have it. With
  the noise off the engine is within 1.6 points of the prototype. The noise alone swings seed 23's deep share 68 to 76%.
  The pass takes 60 to 90 ms on a 1024 map and 1.1 s on 4096.

## Defaults (to confirm or change)

- Storage: one byte a tile in decimetres, in its own array and save chunk, so a depth survives the docks, quays, buoys
  and platforms built on it. Anything deeper than 25.5 m reads 25.5 m, deeper than any draft. An old test save loads
  with all water at 25.5 m, so its ships sail as before.
- A ship sails a tile only when it is at least its draft plus 0.5 m deep. Locks pass any ship the water on both sides
  passes. The hovercraft ignores depth.
- Draft runs from empty to loaded with the load. Drafts in metres, loaded then empty: ferry and mail boat 2.5 both,
  Whitgift barge 3.5 and 1.5, box ship 6.5 and 4, reefer 6.5 and 5, small tanker 8 and 4.5, milk tanker 7.5 and 4,
  flatbed 7 and 4, livestock 6.5 and 4.5, dredger 6.5 and 3.5, big tanker 14 and 7, big bulk carrier 13 and 6.
  The free boats run at 2 (pilot, crew boat, workboat) and 4.5 (tug). The ship set gives them as badges, as it gives
  `peeps_ship_length`.
- Load cap: a ship stops loading at the deepest draft that still finds a path to its next stop, and leaves part full. A
  full load order counts that draft as full, so the ship never waits for cargo it cannot take. Its window says why, as
  "Loaded to 60%, 8 m on the way". A ship that finds itself deeper than its way ahead allows, as with cargo kept aboard
  past a stop or an order changed after loading, leaves the excess at the stop: what it loaded there goes back, the rest
  gets off as a transfer.
- A stop a ship cannot reach even empty makes it lost, with the engine's lost news.
- Path: YAPF checks each tile's depth. The water regions keep one patch labelling per depth step at the band edges,
  only in regions where that step splits the water, so open sea costs nothing (`water_regions.cpp` allocates labels
  only for a region of more than one patch already).
- New water: land lowered to sea level floods at 2 m, a canal is dug at 4 m. Dredging deepens both.
- Industries built on water stand where their ships reach them loaded: sand banks and fishing grounds on medium water or
  deeper, offshore platforms on deep water, fish farms on medium water only, as sheltered pens. Sea industries keep the
  one per town rule, so seed 11 places 14 to 19% fewer than before depth (21, 22 and 18 against 26, 26 and 21) and seed
  23 is within 10%. Port towns from world generation pick coast with medium water within 3 tiles.
- Readouts: the land info of a water tile shows its depth, the ship's purchase entry and details show its drafts,
  and a station window with a dock shows the deepest draft its berths take.
- Depth view: with the dock, quay, pier, ship depot or dredging tool open, water shows the four bands in chart colours
  with soundings, and the smallmap gets a depth mode. In every look choice. Built in 5a.
- 8bpp blitters ignore brightness, so they show plain water. The depth view still works there.
- Dredged water stays deep, belongs to nobody and costs nothing after. No silting.
- Dredging targets go in 0.5 m steps up to 14.5 m, the big tanker's 14 m loaded draft plus the 0.5 m under its keel.
- Dredging is instant, as lowering land. Each metre dug on a tile costs a quarter of a canal tile, paid at once. It
  needs no depot in reach, and each tile dug counts against the company's terraform limit.
- Pilots and tugs stay as step 4 has them.

## Round 1 (2026-11-20)

The user answered "1b" on 2026-11-21 and took the defaults above without change. Question 2 was settled in Rounds 2 and 3.

1. The look of depth on the map, previewed on a seed 11 coast at normal zoom, shaded by the prototype depth. Agreed B.
   - A, tile shades. Each water tile one brightness by its depth, sandy speckle on flats. Cheap, one brightness per
     tile through the engine's palette brightness bits, and keeps the water animation in 32bpp. Mixed shelves show
     a checker of tiles.
   - B, smooth shades. Brightness runs across each tile from its corners' depths, so shelves fade from light to dark
     and the river channel reads as a dark lane. Built as one draw: the 32bpp blitters light each water pixel from
     its tile's corner depths, the rest light the tile by their mean ([water-depth-code.md](../water-depth-code.md)
     Look). My pick.
   - C, plain water as today. Depth shows only in the depth view.
   - The flats' sand overlay in A and B is art from the art pipeline (Seedream, tone and grain matched). The preview's
     speckle stands in for it.
2. Dredging, how a company deepens water.
   - A, a dig tool. Drag over water, each tile goes a step deeper at once for a price per tile, as lowering land.
   - B, the port's dredger. Drag to mark tiles and pick a target depth. The port's free dredger, a Zeeland hopper on
     the tug code, works the marks a tile at a time and dumps the spoil at sea. Its crew are hired staff from the
     town, paid like tug crews. About a year for a 20 tile lane 5 m deeper. My pick, as tugs and pilots set the
     pattern.
   - C, bought dredgers with orders. The company buys Zeeland hoppers and orders them to work marked tiles. Each load
     is sand, which goes to a glass works like a sand bank's. The most play and a new order type.

## Round 2 (2026-11-21)

The user answered "B priced" on 2026-11-22. On look B's sand they wrote "there is way too much sand and we need
less and also more homogeneous", so the flats draw on fewer tiles with an even grain (Look in
[water-depth-code.md](../water-depth-code.md)).

- User on question 2: "i like 2b but also wouldn't it be inconsistent with land tools costing money (but water not
  costing)? if you think 2a is too much of a usability pain for the user i can totally understand".
- Right: in B only the crew's wages cost, far below what lowering land by the same amount costs. Fix B with a price.
  A is not a usability pain, it is the simpler tool. Priced the same, A and B differ only in instant work against a
  dredger seen working for months.
- B priced (my pick):
  - The tool works like the land tools. Drag over water, pick a target depth, and see the price before confirming.
  - Each metre dug on a tile costs a quarter of a canal tile, as a canal is dug 4 m deep. A 20 tile lane 5 m deeper
    costs as much as 25 canal tiles.
  - The company pays each tile as the dredger finishes it. Marks it has not reached cost nothing to cancel, and with
    no money the dredger waits.
  - The crew stay hired staff on wages, as tug crews.
  - The station window shows progress, such as "Dredging 12 of 20 tiles, about 5 months left", and the depth view
    marks the tiles still to do.
  - The dredger sails from the company's ship depot nearest the marks, within 64 tiles on its water, as tugs do. Marks
    out of reach are refused with that reason.
- A priced: the same price, paid at once, the water deeper at once.

## Round 3 (2026-11-22)

On the part 2 station line "Dredging 3 tiles, about 48 months left" (a depot with almost no crew) the user wrote "is bs.
we cant have that. make it an A priced insta-build tool like the landscape tool", and picked B for the depth: "i'd pick
B". So the marks, the dredger and the station line go, and the price list chooses the depth.

- The question was what happens when the player lets go of a drag over water with the dredging tool.
- A, a small tool window that keeps the depth between drags, the price shown after each drag.
- B, a list at the cursor when the drag ends. Each depth shows its price for the area, the one the company's ships need
  is marked, and a click digs it. Picked.
- C, no choice. The area goes to the deepest loaded draft plus 0.5 m, with a yes or no box showing the price.

## Build plan

- 5a. Depth map: the array and its save chunk, world generation, the look and the depth view, the land info line.
  Built.
- 5b. Ships by depth: drafts from the ship set, the path check, the load cap, lost news, industry and port town
  placement by depth, the readouts. Merged, its code in [water-depth-code.md](../water-depth-code.md) Ships.
- 5c. Dredging, A priced with the depth list at the cursor (Round 3). Merged, its code in
  [water-dredging-code.md](../water-dredging-code.md).
- 5d. River barges and push convoys beside the Whitgift barge, shallow drafts, ship set items 33 on. Round 1 agreed,
  built in two parts as [river-barges.md](river-barges.md) Build plan has it. Both built.
