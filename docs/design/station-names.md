# Station names
Current rules: [World generation](../systems/world-generation.md). This page records how they were decided.

Status (2026-11-12): direction B with ideas 1 to 7 agreed, all three steps built (words by kind, road words and
districts, the rename box Ideas list). Asked (user, 2026-11-12): "i want automated station names (central, north, south,
halt, transfer, etc) to be a bit more expansive ... making it a bit more context relevant if possible. anything else
is welcome".

## How names work now

- `GenerateStationName` (`jgrpp/src/station_cmd.cpp`) names a station once, when it is founded. A part joined later
  keeps the name. The name is a `STR_SV_STNAME_*` string with the town as its parameter, shown in the world's language
  ([world-language.md](world-language.md)), and each word is used once per town.
- Order: an industry within 7 tiles names it after the industry (our industry set gives each industry a station name,
  the stores give none). Then airport, oil rig, dock or heliport by kind, Mines, the plain town name inside the
  suburb radius, JGR's NewGRF extra names (none in our sets), Central within 8 tiles of the centre, Lakeside, Woods,
  Valley or Heights by height against the centre, the compass word on the station's side of the centre, then in fixed
  order Transfer, Halt, Exchange, Annexe, Sidings, Branch, Upper, Lower, and last "Station #N".
- Problems:
  - The tail is an order, not a meaning. A town's sixth station is "Transfer" whatever it is, and a bus stop can be
    "Sidings".
  - Bus, tram and truck stops share one pool with rail, so stops use up the rail words and a city's tenth stop reads
    "Station #1".
  - The Spanish strings are OpenTTD's translation: "Proximidades de" for Sidings, "Lago de" (lake of) for Lakeside,
    "Cumbres de" for Heights, "Transferencia".
  - Lakeside needs 5 water tiles and the map edge within 20 tiles, a sea test, so a river or inland lake never names
    a station.
  - The game knows far more about a place than stock uses: quarter zones (green strip, allotments, warehouse, pitch,
    works), stores by kind (grocery, restaurant, gas station, general store, school, hospital, builder's yard,
    university), hotels, rivers and coast from world generation, bridges, neighbour towns, other stations.
- Station names are saved as raw `StringID`s and the `STR_SV_STNAME` block sits at a fixed id (`##id 0x6000`), so
  new words need their own block and a saved index, the way JGR's `extra_name_index` works, not strings inserted in
  the old block.

## Ideas

1. Landmark words. The nearest thing of note within about 4 tiles names the station:

   | Near the station | Spanish | English |
   |---|---|---|
   | town centre | Plaza Mayor | Market Square |
   | school, university | Colegio, Universidad | School, University |
   | hospital | Hospital | Hospital |
   | grocery or general store | Mercado | Market |
   | hotel | Hoteles | Hotels |
   | warehouse zone | Polígono | Industrial Estate |
   | works quarter | La Fábrica | Works |
   | pitch | Polideportivo | Sports Ground |
   | allotments | Las Huertas | Allotments |
   | green strip | Parque | Park |
   | river | La Ribera | Riverside |
   | bridge | Puente | Bridge |
   | sea coast | Playa | Beach |
   | hill above the centre | El Alto | Heights |
   | a rail station (for a stop) | Estación | Station |

2. A pool per kind, so stops never use up rail words:
   - Rail: town level. The town name, then landmark or compass words. "Apeadero" (Halt) only for a small station
     outside the built-up area. "Mercancías" (Goods) for a station in a warehouse or works zone.
   - Bus and tram stops: street level, the landmark words above, then roads.
   - Truck stops: Polígono, Almacenes (Depot), Muelle de carga (Loading Bay).
   - Docks: Puerto (Harbour) on the sea, Embarcadero (Landing) on a river or lake.
   - Airports: Aeródromo (Airfield) for the small ones, Aeropuerto (Airport) for the rest.
3. Road words for stops: on the main road out to a neighbour, "Carretera de <neighbour>" (<neighbour> Road), on a
   ring road "Ronda". Long Bugos names make this long, so only for short neighbour names.
4. Spanish rail style: town and place joined by a hyphen, as Adif names them (Zaragoza-Delicias,
   Sevilla-Santa Justa): "Santa Cruz del Grillo-Polígono". English keeps a space.
5. Named districts in place of the tail (Transfer to "Station #N"): a pool of real barrio names (Las Eras, El
   Ensanche, Barrio Nuevo, San Roque, La Fuente, El Molino, La Ermita), or Bugos-themed ones like the towns (Las
   Golondrinas, El Grillo, La Cigarra).
6. Short map signs: a stop's sign on the map drops the town part, since the town is right there. Lists and windows
   keep the full name.
7. Suggestions in the rename box: the rename window offers the landmark and district words that fit the station, so
   a player who renames picks in one click.

## Directions

- A, landmark words for every kind (ideas 1, 4, 5). One shared pool, new checks before the compass, the new words in
  place of the tail. Smallest change.
- B, a pool per kind (ideas 1 to 5). Each kind has its own words and order. My pick.
- C, B plus named districts: zones and other quarters get a district name once, stations take it, and the same name
  can later show in the peep window ("Home: Las Huertas") and the town window.
- Ideas 6 and 7 go with any direction.

## Preview: one town under B

Santa Cruz del Grillo (Holy Cross of the Cricket), 12,000 residents, on a river, stations in the order built.

| Station | Now | B, Spanish | B, English |
|---|---|---|---|
| rail, centre | Santa Cruz del Grillo | Santa Cruz del Grillo | Holy Cross of the Cricket |
| bus, centre | ... Central | ...-Plaza Mayor | ... Market Square |
| bus, by the school | ... Norte | ...-Colegio | ... School |
| bus, by the river | Valle de ... | ...-La Ribera | ... Riverside |
| rail, warehouse zone | ... Este | ...-Mercancías | ... Goods |
| bus, by a grocery | ... Sur | ...-Mercado | ... Market |
| truck, warehouse zone | ... Oeste | ...-Polígono | ... Industrial Estate |
| bus, at the rail station | ... Transferencia | ...-Estación | ... Station |
| bus, new estate | ... Parada | ...-Las Eras | ... Threshing Floor |
| rail, small, out of town | ... Intercambio | Apeadero de ... | ... Halt |
| bus, by the hospital | ... Anexo | ...-Hospital | ... Hospital |

## Agreed

User, 2026-11-12: "i like all of your ideas". Districts are agreed in their own section, at the end.

- Each kind names from its own list, by the kind the station is founded as. Bus and truck stops both arrive as
  `StationNaming::Road` today, so the stop type is passed down. A word is used once per town across all kinds, as
  stock does. The stock industry check stays first for every kind.
- Rail: the plain town name, Mercancías (Goods) in or by a warehouse or works zone, "Apeadero de <town>" (<town>
  Halt) outside the built-up area, Central near the centre, the landmark words, the compass words, stock's numbered
  fallback.
- Bus and tram stops: Plaza Mayor near the centre, the landmark words, Estación (Station) by a rail station, the road
  words (step 2), street words, the compass words, the fallback. Street words, Spanish then English: Calle Mayor Main
  Street, Calle Real Royal Street, Calle Nueva New Street, Avenida Avenue, Paseo Promenade, Glorieta Roundabout, Calle
  de la Iglesia Church Street, Camino Viejo Old Road. A stop is on a street, so a street word names a place the
  player can see.
- Truck stops: Polígono (Industrial Estate) in a warehouse zone, Almacenes (Depot), Muelle de carga (Loading Bay), the
  compass words, the fallback.
- Docks: Puerto (Harbour) on the sea, Embarcadero (Landing) on a river or lake. Airports: Aeródromo (Airfield) for
  the small types, Aeropuerto (Airport) for the rest. Oil rigs and heliports as stock.
- Spanish joins town and word with a hyphen, English with a space.
- The new words sit in their own fixed-id string block inside the savegame region, so a save keeps them by id with no
  save change.
- Map signs of bus, tram and truck stops named from the new block show only the word. Lists, windows and every other
  kind keep the full name. A renamed station shows its own name.
- Rename box: a suggestions dropdown beside the name field (user, 2026-11-12).
- Step 1: the lists, the landmark checks, the hyphen and the short signs. Step 2: the road words, which store the
  neighbour town in the save, built together with districts. Step 3: the rename box suggestions.

## Built

Step 1 (2026-11-12), with these rules picked in the build:
- Landmarks: the station's own tiles, then a ring of 4 tiles round its area, nearest first. A word the town used
  falls to the next landmark. One tile reads zone, store (hospital, university, school, market), hotel, bridge,
  river, sea or lake, rail station, in that order.
- Apeadero: no house of any town within 6 tiles of the station's area, the reach a town zone keeps from its houses.
- Aeródromo: an airport whose state machine has the short strip flag (stock Small and Commuter).
- El Alto: the station stands 2 height levels or more above its town's centre. Plaza Mayor: the centre tile lies
  within 4 tiles of the stop's area.
- Sea: sea class water whose flood reaches 2 tiles from the map edge or passes 65,536 tiles. A flood tags the water near
  the station before it heads out, so a naming floods each body once. Smaller water is a lake, named La Ribera, and
  its dock Embarcadero.
- A dock is judged by the water past its flat tile, where ships stop, since `CmdBuildDock` clears its own water before
  naming it.
- Spanish takes "de" for Apeadero, Puerto, Embarcadero and Aeródromo. Compass words and Central keep stock strings.
- A town's second airport, dock or heliport takes the bare town name, then Central, then a landmark, then a compass
  word. Stock Mines, Woods, Lakeside, Valley, Heights and the tail from Transfer to Lower are no longer given. A mine
  station is named by the industry check. Stock Halt and Heights count as Apeadero and El Alto, so a save from before
  step 1 never shows either twice in a town.
- A truck stop looks only at town zones, since it takes no other landmark.
- A sign shows only the word for a bus, tram or truck stop with no rail, dock or airport part, named from the new
  block and not renamed.
- Test, `peeps_stnames` on ai4sets.sav: 131 renamed, none to the fallback. Bus: 36 Plaza Mayor, 11 landmark
  (market, hospital, school), 4 street. Rail: 14 Apeadero, 13 compass, 5 landmark (river, bridge, hospital), 4
  industry, 1 El Alto. Truck: 25 Almacenes or Muelle de carga, 18 industry. No rail station took the bare town name,
  since the AIs build outside the suburb radius.
- The save has no zones, docks or airports. Zones laid by `peeps_zones next` with rail stations beside them gave
  Mercancías twice, Polígono and Polideportivo.
- `peeps_dock` on ai4sets.sav: 230 docks, 48 Puerto, 146 Embarcadero, 22 landmark, 6 town, 4 compass, 4 industry,
  none named differently once built. Airports have no test command, so their words are untested.

Step 2 (2026-11-12), districts and road words, with these rules picked in the build:
- A town keeps its districts in `Town::districts`, in the order named: label tile, reach, name, source (satellite or
  zone) and residents level. A hamlet can join as another source. A district lives as long as its town.
- A zone step of 3,000 names level 0, a step of 10,000 or more names its residents / 10,000. The first call that lays
  zones of a level names its district, on the largest zone (by tiles) laid in that call, at generation and in play.
- A zone district's label sits on the zone's centre tile and its reach is the zone's area plus 8 tiles. A satellite's
  label sits on the satellite's centre, its reach the satellite's core radius plus 6, grown with the satellite.
- A satellite names its district with its first house, so one that gives up with none leaves no label. A later
  satellite on the same centre takes the district again.
- The name: a hash of the town index and its district count picks one of 38 names (22 real barrio names, 16 Bugos
  creatures), then steps forward past names the town used. Barrio (Quarter) once all are used.
- The name shows in the world's language like every other name ([world-language.md](world-language.md)).
- The map label: small font, white with a shadow like a town name, 8 pixels above the label tile, drawn at normal zoom
  and closer, under the town names. Light grey was lost on grey roofs. Hidden with the town names. A click passes it.
- A stop takes the district whose label lies nearest among those whose reach holds its tiles, and each district once
  per town. Trucks take district and road words after Polígono, before Almacenes.
- Ronda: a stop on the main road type, owned by the town, of a city (`larger_town`), 8 to 40 tiles from the centre,
  where a walk along joined pieces of that road at the stop's distance (slack a fifth, at least 3) reaches 5 of the 8
  octants round the centre, which a straight road passing by never does. Once per town, tried before Carretera.
- A bay stop is judged by the main road on any side, both while founded and once built, so its name holds.
- Carretera: a stop on the town's main road, 6 tiles or more from the centre, within 30 degrees of the line to a main
  road neighbour whose name is 12 characters or fewer, where the main road leads 16 tiles nearer it or within 8. The
  neighbour nearest the line wins, each once per town.
- The user kept the 12-character limit (2026-11-12), so with long Bugos names Carretera stops stay rare.
- A station saves its district index (`name_district`) and road neighbour (`name_neighbour`), v62 (76d4e1afd7). A deleted
  neighbour leaves "<town> Road" (Spanish "<town>-Carretera").
- Test, a new 1024 map (seed 4242) with our sets: generation named 15 districts in 13 towns, each on a zone of its
  town, 11 to 40 tiles from the centre. `peeps_districts stops` in 7 towns: 9 district, 4 Carretera and 1 Ronda
  stops, each after the landmark words its town had left. The 7 neighbours with no stop all had names over 12 letters.
- Test, ai4sets.sav: `peeps_districts owed` named 15 satellite districts, 2 satellites having no house. 3,000 zones
  laid in play named 2 more, one by `peeps_zones next`, one by growth. `peeps_stnames`: 1 bus and 1 truck district, 1
  bus and 1 truck Ronda.
- A save and load kept all 17 districts and 227 station names and signs. Every test stop kept its name once built.

Step 3 (2026-11-12), the rename box Ideas list, with these rules picked in the build:
- The box is `QueryStringIdeasWindow`, a subclass of the stock query box in misc_gui.cpp fed by a small
  `QueryStringIdeas` interface, so the stock box stays as it was and the station words stay in station_gui.cpp.
- Founding and the list share one ordered offer of words (`OfferStationWords`), so the list never offers a word
  founding would not give. Founding keeps the first free word, the list keeps them all in that order.
- The list leaves out the industry check and NewGRF extra names, and a station named for its industry (oil rig) has none.
- A word whose full name another station shows as a typed name is left out, as the stock box refuses a duplicate.
  The command cannot compare names, since they differ by language.
- OK on an untouched pick posts `CmdSetStationWord` (word, district, neighbour), which rechecks ownership and that the
  word still fits and is free. OK on the current word changes nothing. Any edit goes through the stock rename.
- The button re-lists every 100 ticks while the box is open, so it follows the map.
- Test, `peeps_stwords check` on ai4sets.sav after `peeps_stnames`: 134 stations, 778 words listed, 121 named by their
  first free word, 13 with none free. Every name matched the list and read current after. 94 stop signs showed the word
  alone, 1 a compass word, which keeps the full name. No word repeated in a town.
- Refused as they should be: 23 of 23 taken words, 134 of 134 words that do not fit, 121 of 121 tries by another company.
- In the Spanish box on a RoadRunner stop, picking Mercado filled "Beston-Mercado" and OK renamed it. As a spectator
  the same OK was refused as RoadRunner's property.
- Sync test, 4 months: 6 posts sent from the server as RoadRunner renamed its 3 stops alike on both sides and the other
  3 were refused, with no desync.

## Districts

Agreed (user, 2026-11-12, "then yeah that works"), after asking that a district name never hide from the map.
- A satellite suburb gets a district name when it is founded, and keeps it after it merges into its town.
- A town names one district at each size step from 3,000 residents: 3,000, 10,000, then every 10,000. The district
  sits on the largest zone that step laid (the quarter zones of the house set).
- The game draws each district's label on the map, like a town name but smaller and lighter, shown only zoomed in.
  Never a player sign, so it moves with no one and every client draws it.
- Names mix real barrio names (Las Eras, El Ensanche, Barrio Nuevo, San Roque, La Fuente, El Molino, La Ermita) with
  Bugos creature names (Las Golondrinas, El Grillo, La Cigarra).
- My pick for the build, not yet seen by the user: a stop inside a district takes its name after the landmark words
  and before the street words.
- Districts and the road words share a save change: a saved district list and the neighbour town of a road stop,
  with an `XSLFI_PEEPS` bump. Step 2 builds both.
