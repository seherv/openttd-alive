# Roads and town streets: U-turns, bus bays and lay-bys

Discussed from 2026-10-19. Open parts are in TODO.md.

- U-turns (agreed 2026-10-20, built first). Today a road vehicle turns only at a dead end, a bay stop, a depot or by the
  Turn around button (`CmdTurnRoadVeh`), and YAPF plans forward only, so a vehicle whose way lies behind it drives on to
  the nearest of those or round a block. Vehicles turn only where the player builds for it (user, 2026-10-20). Every
  drive-through road stop lets a vehicle turn, replacing the plain drive-through stop, since a bus turning at its stop
  covers most turns a line needs. When a vehicle's order advances at a drive-through stop, or at a road waypoint in its
  orders, YAPF searches from both ways out of that tile, the reversed one priced at the turn's time plus
  `pf.yapf.road_reverse_penalty`, the way YAPF rail weighs reversing at its origin. The vehicle turns on that tile when
  going back wins. No turn mid-road or at a stop on a one-way road, and trams only where their track lets them. Bay
  stops, dead ends and depots turn vehicles as before, and the town streets' cul-de-sacs add more. The Turn around
  button keeps today's rules unless the user objects. Turns at stops go before the town streets, since closing the stubs
  takes away the dead ends vehicles turn at today.
  - Built 2026-10-20 (jgrpp ec8c53f). The check runs only where the order advances: at the stop the vehicle just left,
    or a waypoint or via stop it just passed. A turn costs a tile of time over driving on (`ROAD_TURN_COST`), since a
    bus took 20 ticks longer leaving a stop to turn than to drive on. The weighed stop's own tiles charge neither way
    `road_stop_penalty`, but their occupancy still counts. Measured with `tools/uturn/` (median trip ticks, before >
    after): a bus whose next stop is behind it on a 64-tile loop 1931 > 232, articulated trucks 2135 > 236, a 2-tile
    stop 1917 > 260, a tram 1809 > 357, a bay stop's far way 783 > 264, a one-way stop unchanged at 1931. A waypoint in
    the orders turns buses, one beside it but not in the orders never does. A tram stop on a curve refuses the turn and
    drives to the line's end as before. A bus that turns into a lane where a stopped bus blocks the stop waits behind it
    until the 1480-tick blocked rule lets it through (2976 > 2789), with no deadlock. `road_reverse_penalty` is 200 (2
    tiles). Over 6 months of `ai4sets.sav` at day length 28, turns fell from 3851 at 0 to 3358 at 200, 2865 at 400, 1494
    at 800 and 690 at 1600. Road revenue for all companies was 322k before and 325k to 334k at every penalty, with road
    vehicle counts unchanged. The most turns by one vehicle was 223, a shuttle, and turns happen only at order advances,
    so no vehicle turns back and forth. The save has about 180 drive-through stops, none from a NewGRF, so NewGRF stops
    went untested in game. The Turn around button keeps its rules, except that a turn it starts while blocked on a
    drive-through stop now carries on once the way clears. A vehicle turning on a stop tile leaves its own lane's
    occupancy count but joins the other lane's only at the next stop tile. `check_caches` found nothing in any run. A
    dedicated server and a joining client stayed identical through the standing 16-month sync test, the play test
    passed, and the bench took 3.74 s against 3.09 s for stock JGR.
- Bus bays (user, 2026-10-20: "a widening of the road and maybe some dotted yellow line, not a literal box", "draw the
  bus in the wide part". Built 2026-10-20 in jgrpp ee3e854 and main beac4c1, replacing the roads set's lane boxes). A
  drive-through bus stop with default graphics on a road draws its road widened into the pavement on each lane's kerb
  side, 3 units since the lay-bys, leaving a strip for the furniture. A straight, flat, paved road beside it at the same
  height carries a 6-unit taper, else the bay ends square at the tile edge. OpenTTD's shelters reach the kerb, so none
  fit beside a bay, and every look redraws the furniture, the same for every company. The engine draws the bays from
  `road_lights.grf`, not the roads set, since a NewGRF can replace only the stop's 4 sprites while the tapers lie on the
  neighbouring roads, and since the art and the shift then share one test (`IsBusBayTile`). A bus that stops there, or
  stopped there last, is drawn 3 units toward its lane's kerb on the stop tiles, on both drive sides and in both lanes
  of a one-way road. The shift eases in over the taper or over the last 4 units before a square end. Measured with
  `peeps_bays`: a bus stands at frame 11 of a stop tile and a queued one at frame 3, so a standing bus always sits
  wholly on the stop tiles and in the bay. The sort box moves into the bay with the drawn vehicle (user, 2026-10-22, a
  semi drawn over the bus passing it), and clicks hit the drawn vehicle. Trams, buses passing through, barred from
  another company's stop or driving through another stop of the station they just left, and NewGRF stops draw as before.
  It costs about 6.3 ns per bus part on the standing save, on GUI clients only. First shipped look: `dotted_shelter` (a
  straight taper, a dotted yellow line, a glass shelter with a slate roof). Left as scratch builds: `dashed_pole` (a
  curved taper, a dashed line, a sign pole on the front side only, since Gemini dropped the back one and the key ran out
  of credit before a redraw) and `plain_shelter` (a curved taper, no line). Contact sheets:
  art/road_stops/contact_*.png. Known: a bus passing back through a stop it just stopped at, after a turn, eases into
  the bay on its side.
- Road stops that hold more (user, 2026-10-21, shaped 2026-10-22). Lay-bys replace the default drive-through stop: every
  drive-through stop with default graphics, bus and truck, is a lay-by (user: "this is a replacement for default drive
  throughs"), and stops from a NewGRF stay in the lane. Through traffic ignores a vehicle loading in a lay-by, vehicles
  calling there queue behind it, and a lay-by holds only what fits wholly inside it, so a vehicle that does not fit
  loads in the lane as today. Lay-by tiles of one station and stop type in a row are one lay-by, as drive-through tiles
  already form one run (`IsDriveThroughRoadStopContinuation`), so 2 tiles take a semi (11 eighths) or 2 buses. A vehicle
  pulling out waits for a gap, and after 90 ticks traffic behind gives way to it. Lights treat a lay-by as open road for
  passing traffic. Deep bays (user, 2026-10-22, A): a dead-end yard off the street built on drive-through stops, 1 to 4
  tiles deep by drag, where vehicles load nose to tail and turn at its head, or where they stand once loaded. It holds a
  bus a tile or a semi per 2, drawn as a yard with loading docks, and several side by side make a dock. A lay-by does
  not cure a line's own buses queueing at their stop, which only a longer stop and spacing cure (TODO.md timetables).
  Depth (user, 2026-10-22: "3 units with overlap is perfectly okay"): a lane is 4 units across and the pavement beside
  it 3.5, so the bay is drawn 3 units deep while the rules treat the loader as clear of the lane, and a passing vehicle
  overlaps it a little on screen. The bay is the road's pavement with a hole cut in it (user, 2026-10-22: "there should
  be no transition in color"): its kerb and floor take OpenGFX's own kerb and gutter pixels and the pavement round it
  stays the road's, so only the yellow line and the furniture come from Gemini.
  - Built 2026-10-22 (jgrpp 8af06a7). Buses keep `dotted_shelter` and trucks get `loading_dashed`, each taper in its
    stop's look, cut 3 units deep from Gemini's 2-unit pictures. A vehicle that stops to load and fits wholly inside
    stands in the lay-by (`RoadVehicle::layby_station`, saved from `XSLFI_PEEPS` v36), and through traffic, lights and
    YAPF ignore it. One that does not fit loads in the lane and holds traffic up as before. Measured fits: 1 tile holds
    a bus or a semi, and 2 tiles hold 3 buses or 2 semis. A second bus queued in a 1-tile lay-by sticks out 1 unit and
    loads in the lane. A caller held up at a tile edge behind a semi now loads where it stands, which stock did only
    mid-tile, so a semi and a truck behind it share a 2-tile lay-by.
  - The gap: a vehicle pulls out once nothing in its lane is beside it or moving within 16 units (a tile) behind its
    rear. Over 4 months of `tools/layby/` (10 rows, 521 pull-outs): mean wait 1.9 ticks, 5 give-ways at 90 ticks, no
    backstop. A vehicle whose next order is the same stop loads again where it stands, with no wait for a gap. At 32 and
    48 units the mean wait rose to 15 and 19 ticks with 20 and 34 give-ways, and free trips slowed from 948 to 982
    ticks, since every terminal is a lay-by too. At 0 none waited. Through trips past a loader in its lay-by took the
    free row's 948 ticks, past one loading in the lane 983 in the median and 1166 at most. Buses turned back from a
    lay-by 14 times on the turn row, a semi in a 1-tile lay-by let buses past at free speed, and both sides of a road
    load with traffic both ways at free speed.
  - A queued vehicle's rear may stick 2 units into the taper at the lay-by's entry (user, 2026-10-22, "b is fine", jgrpp
    b0793dc), so 1 tile holds 2 buses where a straight paved road meets its entry. A square end, beside a junction or
    street trees, keeps the strict fit, where the second bus loads in the lane. Checked on a town stop with two buses
    waiting for a full load: both stood in the lay-by, and a dedicated server and a joining client stayed identical for
    3 months.
  - Yards (user, 2026-10-29). A deep bay is its own stop, the yard, not a dead-end lay-by, so a road edit elsewhere
    never turns one into the other. The 4 bay facings in the bus and truck stop windows build a yard, dragged 1 to 4
    tiles deep and several bays wide, and the old one-tile bay stop goes away, as lay-bys replaced default
    drive-throughs. A 1-tile yard holds 1 bus where the bay stop held 2. In the engine a yard is a run of drive-through
    tiles with a yard flag and its facing, so the dead-end turn and the queue behind a loader work as on any run.
  - Taken unless the user objects: the stop command builds a yard for every default bay stop, AIs included. A yard's
    head is a dead end, so a road toward it is refused, and so is a yard whose head would meet one. Vehicles load nose
    to tail in the inbound lane and turn where they stand once loaded. A yard is no lay-by, so nothing in it shifts or
    widens. The shed stands on the right as one looks into the yard from the street, beside the inbound lane's loaders.
  - Built 2026-10-29 (jgrpp ca4b900), drawn as plain road until its art round. A vehicle heading in waits at a tile edge
    while the tile ahead holds another, so a yard holds one bus, box truck or semi a tile, each loading where it waits
    and turning there once loaded. Checked with an AI's yards 1 to 4 deep (docs/sets-road.md `deep_bay_show`): 32 builds the
    rules must allow or refuse came out right, no road met a head, no vehicle loaded with its tail on the street, and
    callers behind a multi-temperature reefer semi waited at most 300 ticks. A server and a joining client stayed
    identical for 16 months. The drag stops at the deepest bay the build allows, counting the yards it joins, and
    trims the head when its entry meets a street, so its highlight is what gets built (jgrpp 7c831c2, 05dfdcc).
    Open: the stop window's title still says lorry.
  - Company colour (user, 2026-10-29: "company colors are literally impossible to see right now"). Our lay-by furniture
    had none, where OpenGFX's stops colour about a tenth of their pixels: shelter roofs, flags, bins and the truck
    stop's shed roof. Shelter roofs, the yard shed's roof and sign plates take the company colour, remapped from
    Gemini's shading by lightness and lifted so a dark roof still reads. Frames and glass stay as Gemini drew them. A
    truck lay-by's only furniture was a sign pole whose plate stays a dot at normal zoom. This replaces the yards' thin
    stripe. Mockup: art/road_stops/company_colour_options.png (stock, today, roofs, whole frames, in red, dark blue and
    yellow).
  - Stop furniture like the original stops (user, 2026-10-29: the truck stop's "tiny shed" and "wire fencing" that
    "makes it look industrial", bus stops with signs and a shelter "not just one color"). Picked from
    art/road_stops/stop_furniture_gemini.png, cut in stop_furniture_options.png. Truck lay-bys get `truck_shed` on both
    pavements: a small corrugated metal shed with a company colour roof and a street lamp. The near shed covers part of
    a truck behind it (user). Truck sheds, the lay-by's and the yard's, have dark bottle green walls, so truck stops no
    longer look like the grey bus stops (user, 2026-10-29, picked over timber and brick in
    art/road_stops/shed_wall_options.png and art/deep_bays/yard_shed_walls_example.png). Only truck furniture may take
    the bottle green palette slots 96 to 101, since a few dark greys of the bus shelters fall on them. A low chain-link fence runs along the back of the far pavement only: in 6 tries Gemini
    never drew the near one where sketched on the Y stop, and there it would cover the trucks in the near bay. Bus
    lay-bys get `bus_shelter_sign`: a glass shelter with a dark frame, a company colour roof, a wooden bench and a lit
    poster in its end wall, plus a sign pole whose plate shows a white bus on the company colour. Gemini paints every
    company colour part plain red, the cut puts it on palette slots 42 to 47 and nothing else does, so those slots
    move to the company colour by lightness. The fence's wires are thinner than a game pixel, so the cut keeps its
    posts solid and its mesh as a checkerboard in one grey, like the stock fence. It is the one see-through furniture.
    The yards' sheets take the same pieces. In game from jgrpp 4fbdd14. The bus and truck stop windows show this lay-by
    on their X and Y buttons, as the map draws a 1-tile one: the road either side with its tapers, the widening, and
    the furniture in the player's company colour (jgrpp 096d740). Tram stops and NewGRF stops keep their own pictures.
  - Colour (user, 2026-12-01: both stops "look like gray blobs", the truck stop "almost the same from afar"). Each
    stop gets coloured ground and coloured furniture, so the two differ at normal zoom: a bus bay in brick red asphalt
    with the dotted line, the shelter's end wall a lit warm poster and a planter of red flowers before it
    (`bus_red_floor`). A truck bay is hatched yellow, its shed signal yellow, with two pallets of orange and light blue
    crates and striped bollards (`truck_hatched`). The cut keeps each furniture part in its own colours
    (`PART_SLOTS`), since `FURNITURE_SLOTS` alone turned the poster and the bench grey. Gemini drew hatching as
    standing yellow bars that read as a fence, so the code draws it flat on the floor. The mockups that chose the
    level are art/road_stops/colour/sheet_normal_zoom.png and sheet_2x_zoom.png.
  - Yard looks (user, 2026-10-29, code sketches art/deep_bays/yard_q1_platforms.png to yard_q4_near_shed.png). The
    10-23 raised platforms carry the pieces above. A truck yard has a lamp with a company colour sign plate on each
    tile, bollards at the street ends and the long shed on the rightmost bay's right platform. A bus yard has island
    platforms with one shelter and sign a tile on the right, where the doors open. The lay-bys' colour carries over
    (user, 2026-12-02): each bay's inbound lane is red with the dotted line or hatched yellow, the shed signal yellow,
    each shelter a lit poster and a planter, and each truck island two crate pallets a tile, level with its lamp, where
    no facing draws the pole over them. Only an island carries pallets, since the outer platform's fence hides them.
    The concrete is drawn two greys darker than Gemini's, since it still read too grey, and at one grey in every
    yard (user, 2026-12-02).
    The yard's left outer edge gets the lay-by's chain-link fence. The head ends in a platform across it in a bus
    yard, joining the islands into a U so passengers never cross a lane, and in a kerb with bollards in a truck yard.
    The shed stands full height in a yard facing NE or SE, where it is behind the trucks, and at dock height facing SW
    or NW, where it stands in front of them and a full one would hide the whole bay. In game from jgrpp 67391df. The
    fence and the shed go by bay: a bay is leftmost when its entry has no bay of the stop on its left, read as the map
    draws, so no map bit marks it, and a deeper bay beside a shorter one keeps island halves past the shorter one's
    head. Vehicles stand behind the furniture nearer the viewer and in front of the rest, short of a truck turning at a
    head beyond it, which drives through the bollards, since they stand in the turn. The bus and truck stop
    windows' facing buttons show a 1-tile yard in the player's company colour.
  - Open for the user: a semi fits a 1-tile lay-by, where this entry said 2 tiles. Known: a vehicle that stood behind
    another pulls straight into the lane on screen, a vehicle turning back at a lay-by is drawn in the other side's bay,
    through any vehicle standing there, the predicted shift of a vehicle coming in snaps back when the lay-by turns out
    full, and a light lets a passer in behind a vehicle still on its way to a full lay-by, where it will load in the
    lane.

## Checkpoint: road stops that hold more

road stops that hold more vehicles (user, 2026-10-20). The user wants truck bays deep enough for semis, holding more
vehicles in general. The engine turns a bay stop's vehicle round inside its one tile, each of its two bays holding one
vehicle, so it keeps every articulated vehicle out (roadstop.cpp), and a deeper bay is a new kind of stop. Raised
against it: a drive-through truck stop on a dead-end spur already takes semis off the street and turns them at the stop
(DESIGN.md U-turns), and a stop of several tiles holds several vehicles a lane. Decided (user, 2026-10-21): both lay-by
stops, where a loading vehicle pulls off the lane so traffic passes, and deep bay stops that take semis and hold more
vehicles, built in the engine. Next: shape each one's layout, art and rules, then build. It takes over the roads line's
raised item, the 10-bus jam at a stop, though a lay-by lets only traffic not calling there past, so a line's own buses
still queue one per tile of stop. A design debate, on Opus (user, 2026-10-22). Picked 2026-10-22 (DESIGN.md Road stops
that hold more): lay-bys replace every default drive-through stop, bus and truck, a row of one station's tiles one
lay-by, pulling out after a gap or once traffic behind gives way at 90 ticks, deep bays as a dead-end yard (A), the bay
drawn 3 units deep with the road's own kerb and asphalt. Lay-bys built 2026-10-22 (jgrpp 8af06a7, DESIGN.md Road stops
that hold more): every default drive-through stop, a 16-unit gap to pull out (mean wait 1.9 ticks), trucks in
`loading_dashed`, 3 units deep. 1 tile holds 2 buses where a taper meets its entry (user, 2026-10-22, jgrpp b0793dc).
Open: a semi fits 1 tile, not 2. Deep bay looks picked 2026-10-23 (user, art/deep_bays/, main 9244292 and 93aa932):
buses take `docks`, island platforms with glass shelters, and trucks take `platforms_shed`, raised platforms between
the bays with lamp posts, sign plates and yellow and black bollards at the street ends, plus a freight shed beside
the yard whose roll-up doors open onto the nearest platform. No wall drawn by the yard itself, since it never blends
with a neighbour's art and leads nowhere in the country (user). The shed is art the truck yard draws by itself,
nothing the player places or removes (user, 2026-10-25: "i only wanted them as art"): one building under one roof
along the last bay on the right as seen from the street, the whole bay long, walled at its ends, doors toward the
bay. A lone bay gets one too, and a bay added on that side moves the shed out to it (user, 2026-10-25). Shelter
roofs, the shed roof and sign plates take the company colour (user, 2026-10-29, Company colour above). The final sprites have no see-through pixels (user). The lay-by shelter roof's row of them came from the cut,
filled in main 1eafcde, and every look's Y furniture is now cut from its own Gemini picture instead of the X one
mirrored, with the bus shelter redrawn on slate on both axes so its glass matches (main d80aa7b, 15e3c16, $0.20,
user, 2026-10-25: "the lay by is looking good"), in game from jgrpp c8a7480. Deep bays are yard stops that replace
the bay stop (user, 2026-10-29, Yards above), built in jgrpp ca4b900. The yard sheets to the looks picked 2026-10-29
(Yard looks above) are cut (main 792b527, $2.24, `yard_sprites.py` in docs/sets-road.md), and in game from jgrpp 67391df.
Next: a semi fitting a 1-tile lay-by. A bridge
over a yard needs 3 levels over a truck yard and 2 over a bus yard, so the deck clears the truck lamps, shed and bus
shelters (user, 2026-10-29). A lay-by needs 2 levels, since a stop without its shelter or lamps doesn't read as a
stop (user, 2026-10-29). A tram-only stop and a NewGRF stop keep the stock 1 level, and road added to a tram stop under
a 1-level bridge is refused. With a bridge over the middle bay of 3,
the back bay's shelter roof or lamp heads show above the deck's far railing. A dump of the sort (2026-10-29) shows
them drawn before the deck, so this is the projection, not the sort. They stand beside the deck, 3 to 8 units under
it, so the deck hides their posts and the tops peek out. Kept as the look (user, 2026-10-29), since one level more
clearance would hide them but raise every bridge over a yard. The bus furniture's box tops at 15, under a 2-level
deck's separator, so a bus on the bridge always sorts above a shelter.

Open: the truck loading line's dashes jump where middle tiles repeat, since Gemini's spacing doesn't divide a
tile. Left as is for now, and a redraw costs about $1.10.
