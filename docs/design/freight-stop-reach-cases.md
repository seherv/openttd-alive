# Freight reach of a stop: cases

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

The test rows (R, T and F) of the blueprint [freight-stop-reach-blueprint.md](freight-stop-reach-blueprint.md), split
out to keep each page under the size cap. Terms, parts, joins, data, invariants and skeleton stay there, and its
rules cite these row ids. The design page is [freight-stop-reach.md](freight-stop-reach.md).

## Cases

Reach (R). Each row is one test: build the stop, then read the reached set, `industries_near`, acceptance and output.

| Row | Setup | Expected |
|---|---|---|
| R1 | 1-tile truck stop, a grocery tile 1 away | reached, accepts food, delivers |
| R2 | same, grocery 2 or 3 away, houses 3 away | grocery not reached, houses still give mail and `Town::stations_near` |
| R3 | store 2 away | its 2/8 mail per tile drops out of the stop's acceptance |
| R4 | 6-tile platform along a plant, 1 away from one platform tile | reached |
| R5 | truck stop 1 from a mine, distant-joined to platforms 10 tiles off | the mine's output enters the station and loads on trains |
| R6 | airport, a cargo terminal piece 1 from a plant, a second airport with only an airside piece 1 away, a classic airport 1 away | first and third reached, second not |
| R7 | classic dock, quay and pier tile, each 1 from a refinery | reached |
| R8 | oil rig and fishing grounds with their own neutral station | unchanged |
| R9 | an industry founded 2 away from a standing stop, on land that was in its square | not reached |
| R10 | a store replaces a house 1 away, and one 2 away | first reached, second not |
| R11 | build preview of a road stop, platform, dock, airport piece and classic airport on each tile of R1, R2, R4, R6 and R7 | the Accepts and Supplies lines match the built stop, an airside piece's preview reaches no industry |
| R12 | script `GetCargoAcceptance`, `GetCargoProduction`, `IndustryAccepting`, `IndustryProducing` | industry cargo counts only within 1 |
| R13 | load a save made before the change | lists rebuilt at reach 1, switches kept |
| R14 | load a save, then move the sign of a stop 1 from a grocery and 3 from a cafe | `industries_near` and its distances equal a fresh `RecomputeCatchment` |
| R15 | `check_caches` with an industry 2 from a stop | no mismatch logged |

Stops built for an industry (T), S1.

| Row | Setup | Expected |
|---|---|---|
| T1 | a stop touching one plant, another touching one mine | each built for its industry, serves all its cargo, named for it |
| T2 | bay touching a grocery and a cafe, both buying food | built for the grocery, serves both, food split by need |
| T3 | bay touching a greenhouse and a grocery (buys vegetables), built for the grocery | grocery takes vegetables, greenhouse vegetables off, named by the grocery or its town, never the greenhouse |
| T4 | the same bay built for the greenhouse | greenhouse loads, grocery's vegetable intake off, its other inputs on |
| T5 | long platform built for X, touching Y that sells c to Z | X's pairs first, then by industry index: the lower index keeps c |
| T6 | a second bay built for the greenhouse beside the grocery's bay | its own station, not joined. A distant join by the picker still joins, and T7 applies |
| T7 | player funds a greenhouse beside the bay of a grocery past 16 tiles from every town centre | greenhouse vegetables start off there |
| T8 | player switches both sides of T3 on | greenhouse loads but never drops at its first station, grocery fed from elsewhere, survey skips it for the greenhouse (P9) |
| T9 | the industry a stop was built for closes | `built_for` cleared on every station naming it, T10's too, its switch entries gone, a reused ID inherits nothing |
| T10 | the part that reached the built-for industry is removed | `built_for` kept, shown only while reached, so putting the part back restores it (T19) |
| T11 | a script or AI builds with no industry | built for the industry with the lowest index that the new footprint reaches |
| T12 | a stop that reaches nothing | `built_for` none, named as today |
| T13 | a street bay built before any industry, a grocery founded beside it later, then a bay built for a greenhouse beside it | the grocery keeps vegetables at the first bay, the greenhouse bay is its own station |
| T14 | a part built for X beside a station built for Y that also serves Z, where X sells c to Z | not joined |
| T15 | after T8, a bankruptcy, a company merger and a `check_caches` run | every switch unchanged on every client |
| T16 | the build command's tile no longer holds an industry the part reaches by the time it runs, or holds a new industry under a reused ID | built for as in T11, or for the new industry on the tile |
| T17 | greenhouse off at the grocery's bay B1 and feeding only its own bay B2, vans linking B1, B2 and a cafe's bay | its rate follows the cafe's need and the grocery's, since its vegetables load at B2 and may drop at B1 |
| T18 | on-call van, loading status and window at the grocery's bay, greenhouse off there | no greenhouse vegetables counted, the van does not leave for them, the status names no greenhouse |
| T19 | a stop built for a greenhouse loses the part that reaches it, a store buying vegetables is founded beside the bay and comes on, then the part is rebuilt | the greenhouse settles first and wins, the store's vegetable intake goes off there |
| T20 | a platform built for X over the tiles of a station that serves a trader of X | joins the station under the tiles, the filter passes it |
| T21 | T8's switches, then a save and load and a client joining | every supplier and taker switch kept on both sides |
| T22 | a two-greenhouse network: G1 feeds only R1's bay, G2 only R2's, each R needs 10, each G makes 10 | each G makes 10 for the other's grocery |
| T23 | `peeps_reach round` by a town of 2000 or more: a greenhouse train to a town platform, a van from a bay joined to it calling at two shops' bays, 4 months | the town station takes no vegetables, both shops take some through their bays |
| T24 | T4's bay removed, its grey sign brought back by a bay built for the grocery | `built_for` dropped while grey, then the grocery, greenhouse vegetables off, grocery vegetables on |

Founding (F). Founders: generation, game random, council, store site, prospect, company funding at a chosen tile,
scenario editor.

| Row | Setup | Expected |
|---|---|---|
| F1 | non-store industry founded with a house, store, other industry or object (not owned land or a passage) in its ring | refused, all founders but the editor |
| F2 | store site 1 from a plant | refused (the plant's ring) |
| F3 | store beside a store | allowed, stores have no ring |
| F4 | road, rail, station, owned land or a town passage in a ring | allowed, both at founding and when built later |
| F5 | houses growing into a plant's ring: town growth, backyards, zone and quarter houses, hotels, container homes, hamlets and satellites, house placing | refused at every path |
| F6 | objects placed in a ring: transmitter, lighthouse, company HQ, player object, random objects at generation | refused |
| F7 | two non-store industries with one free tile between them | allowed, the free tile lies in both rings and holds nothing |
| F8 | greenhouse 2 from a grocery: generation, game random, council, store site, prospect | refused (gap of 3) |
| F9 | the same by company funding at a chosen tile, the grocery past 16 tiles from every centre | allowed, ring only |
| F10 | sand pit, refinery, oil wells | a ring tile is sea, river or lake water (not canal), a shore, or land with such water on a side (generation founds before the coast floods into shores), for all founders but the editor |
| F11 | greenhouse by generation, game random, prospecting or a company's funding | within 24 of a town centre and over 16 from every centre, both counted along x plus along y as the near-town band is, on open land |
| F12 | greenhouse co-funded by the council of a town with a thin radius over 22 | found in the council's ring, over 16 from every centre |
| F13 | a town with a store founds another | beside it when a site fits (a store tile within 2, and a road tile within 1 of both), else as today |
| F14 | two store sites 2 apart that face parallel streets | not a shopping street pair, no road tile lies within 1 of both |

The town edge binds every founder but the editor, a company's funding included, as the region check does today: the
ring exists so a player cannot found a greenhouse beside each grocery (design rounds 6 and 7). So T7 and F9 need a
grocery past 16 tiles from every centre.

Left out:
- The scenario editor skips every founding rule, as it skips the region check, since its author places by hand.
- Passengers keep walk zones. Mail and houses keep the square. Neutral stations keep their industry.
- Industries that grow fields: fields are not buildings, so the ring holds.
- The preview's walk-zone templates (`GetAcceptanceOfTiles`, `GetProductionOfTiles`) feed only the passenger figure
  (`station_gui.cpp:131`), so they stay unfiltered.
- `WhoCanServiceIndustry` (the news on who serves an industry) counts every stop in the reached set with orders there,
  switches aside, since a stop serving one side still serves the industry.
- `IndustryReadyCargo` counts packets already at the stops, and a stop where the industry is off holds none from it.
