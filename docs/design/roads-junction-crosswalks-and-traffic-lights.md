# Roads and town streets: junction crosswalks, traffic lights and zebras

Junction crosswalks and the traffic lights decisions up to the Built bullet. Its sub-bullets are in
[roads-traffic-light-lines.md](roads-traffic-light-lines.md) (hold lines, room, stops) and
[roads-traffic-light-tests.md](roads-traffic-light-tests.md) (presses, timings, tests, costs).

- Junction crosswalks (user, 2026-10-20, built, country junctions added 2026-10-22): every T and X junction shows a
  zebra crosswalk on each arm, six white bars between the corners. An arm whose road leads to a motorway ramp or tile
  within 16 tiles has none, and walkers don't cross it (user, 2026-10-29: "we dont need crosswalks on motorway arms"). The engine draws them over the ground from
  `road_lights.grf`, so they show without our roads set too, and the roads set paints the look's middle over OpenGFX's
  own sprites. The paint comes from Gemini (user, 2026-10-20: no code-drawn art, though code may cut, scale, recolour
  and grain it), cut at 1x, 2x and 4x. At normal zoom each bar is a few pixels and the crossing reads as a white checker
  band. The user found the first cut's bars the right thickness but too clean for the pixel world, so the paint now
  matches OpenGFX's upscaled ground: it takes the asphalt's speckle (each pixel's lightness against the road round it,
  shading the white between three slots), and about 1 in 12 of its edge pixels at 2x and 4x shows the asphalt through.
  All 4x paint, the crosswalks, the lit zebra's stripes and the looks', is cut on the 2x grid and doubled (user pick,
  2026-10-20, from the two versions in `close_4x.png`). The user decided (2026-10-20) on plain on every junction and
  zebra stripes for every crossing, so `boxed_x_paler`, their first pick, no longer ships. OpenGFX's own middle "usually
  looks like one lost lane line", so it stays "just an empty square surrounded by the relevant stripes" (user, built
  2026-10-20): the set ships OpenGFX's junctions at normal zoom, which the game scales up like its other roads, with
  each lane dash that reaches the middle wiped, the light ring OpenGFX draws round it too, and the holes filled with
  asphalt cut from elsewhere in the same sprite. A dash whose light ring stays off the middle is kept, so on an arm
  whose crosswalk the junction beside draws it joins the road's dashes. A T's fourth side is its kerb. Before and after
  shots: `art/road_junctions/plain_middle_*.png`. The other looks stay buildable as options, in `art/road_junctions/`
  (contact sheets and close shots at normal, 2x and 4x zoom): `plain` (crosswalks alone), `boxed_x` (a yellow box with a
  corner to corner X, which shows as a cross on screen, in Gemini's amber, too yellow for the user), `boxed_x_pale` (the
  amber dithered with pale lemon), `boxed_x_paler` (pale lemon), `lane_box` (a white box with the centre lines dashed
  through it, at normal zoom it merges with the crosswalks into a dense white ring), `plateau_red` (a raised junction in
  smooth Dutch red asphalt) and `plateau_setts` (raised, in pale grey granite setts near the pavement's colour, like a
  shared space square). Each plateau's ramp catches the light on the bottom left and is in shade on the bottom right, so
  it reads raised. A plateau in red herringbone clinker brick read as dirt at game scale (user) and went. A raised plain
  asphalt plateau with white shark's teeth on its ramps was drawn twice and dropped: at 4x the teeth merge with the
  zebras into arrows, at normal zoom they blot or vanish. Each T is the X's paint on the T's own arms, and a lane box's
  side road guide stops at the through road's centre. Shark teeth on the side arm of a T and dashed guide lines through
  an X were tried in code before the native 2x and 4x sprites and dropped, since they read only at 4x. Where two
  crosswalks would touch, only one is drawn (built 2026-10-20). Each arm is its own sprite, cut from the plain look's
  paint per junction, since OpenGFX's T and X sprites differ on their arms. On an edge two junctions share at the same
  height, a lit junction keeps the crosswalk, else an X over a T, else the north one (lower tile index). An unlit
  junction beside a lit zebra leaves the edge to the zebra's stripes. It is drawing only, reading the 4 neighbours,
  about 54 ns a junction on the standing save (5,987 junctions, 1,104 shared edges, 2026-10-22), and a light change
  redraws the junctions beside it. Contact sheets of each case and look: `art/road_junctions/dedupe_*.png`. Country
  junctions get the same (user, 2026-10-22: "i want ALL junctions to get empty middles and crosswalks", built in jgrpp
  5c29b79): the set also ships OpenGFX's grass junctions with the middle wiped, and `road_lights.grf` holds a second
  crosswalk set cut from them, and a second set of zebra stripes for lit crossings on country roads. Paint keeps to the
  asphalt's greys, since a country road's verge reaches raggedly into the road. A barren roadside draws the grass
  sprites through the bare land palette, and its crosswalks in the same palette. Temperate, the only climate our sets
  run in, has no snow or desert roads, so those get none.
- Traffic lights (agreed 2026-10-20, built after U-turns). Wanted with company vehicles alone (user), for the look and
  the feel of rail signals, though they cannot cure the 10-bus jam. A road vehicle waits only for a vehicle ahead going
  its way (`FindClosestBlockingRoadVeh`), so crossing traffic drives through each other at a junction. The jam is a
  queue from a loading bus back into junctions. After
  1480 ticks blocked a vehicle drives through the one ahead, unless the setting "Prevent road vehicles passing through
  each other when blocked" is on. The user's config leaves it off.
  - Lights stand only on junctions the player lights, with a road toolbar button that also takes them off. Other
    junctions work as today. Buses, trucks and trams all obey them.
  - Lights rest green (user, 2026-10-20: "the default green for vehicles is fine"). A vehicle coming up goes in whenever
    no vehicle inside is on a path that crosses or merges with its own and its way out has room for all of it, as a
    train takes a path signal. While vehicles are inside, the arms whose paths they cross show red. Two vehicles from
    the same arm follow one lane in and never cross, whatever their ways out, while a U-turn, or a vehicle whose way out
    is not known, crosses every other arm (2026-11-21). A lay-by passed on the way out is open road, save a vehicle done
    loading there, which pulls out at the first gap, and a tram calling there. A dead end on
    the way out, a tram's track end too, has no room while another vehicle turns, heads back or is bound there, since
    each turns on that tile and a long one would wait with its tail inside. A tram bound for a stub beside J asks at its
    line for the round trip, the stub kept clear, and holds J till back out (2026-11-22). Back out it skips the exit
    room check, as nothing enters J while it is out. One stopped or broken down on a stub holds J as one stopped inside.
    A stream on one road keeps the other red at most 160 ticks while one that can go waits there, then that road
    gets its turn while one on it can go. After 90 ticks a turn across oncoming traffic goes first, and one
    refused for room past J shuts that exit to later fronts from other roads till it asks with room (2026-11-22). Green
    holds for vehicles tailing close.
  - Peeps press the button, with top priority (user, 2026-10-20). Walkers are drawn on each client, so no vehicle may
    wait for a drawn one. Each walk of the simulation presses instead: it runs along x then y, or y then x by peep
    index, until walk zones give it a real way, and presses every lit tile it crosses at the tick the peep gets there. A
    press never delays the peep. After a press, vehicles within 2 tiles keep green at most 60 ticks, a junction then
    shows amber 24, and once the tile is empty every arm turns red for a 150-tick walk turn, then green again. Walk turns
    come at most once every 160 ticks, end to start, and presses in between wait for the next.
    No press, no walk turn. Vehicles stop before a zebra's stripes during its walk turn, and a junction's walk lamps
    light for it.
  - Zebras (user, 2026-10-20): a straight road takes a zebra crossing in place of lights, with stripes across the road
    and the European blue pedestrian crossing sign on a post at each kerb, no lamps. The same toolbar button builds
    both, and the tooltip and the land info say which. It works like a junction with one road and no amber.
  - Zebra hold (2026-11-21): a zebra holds its traffic like a lit arm, on the zebra tile itself, at its near bar plus
    the held model's reach plus the arm's gap from the same table as a lit arm on that road type. The near bar is 9.5
    units from the zebra's edge on a straight zebra and 8.63 on a bent straight's far side, its bar at the paint. The
    line goes where a lit arm's would, by one rule: on the zebra where every model's line fits with a drive step to
    spare, else on the tile before, else at the zebra's edge. Held tails stand on the tile before either way, so a zebra
    holds at its edge unless that tile is plain unlit road a lit arm's line could stand on. A bent straight's mixed side
    holds at the edge, since its tile before is a junction: its traffic waits before that junction as unlit traffic
    does, 12 to 18 units from the stripes where a lit arm leaves 0.5 to 1.5. Only a hold on the junction would bring it
    closer, and the junction stays clear (2026-11-21). No tram comes that way, as tram track takes no pieces. Trams hold
    at zebras the same way, articulated ones included, their front at the line and no part on the stripes. The room rule
    between two lights measures from where the zebra's traffic stands on it. A zebra is refused 2 or 3 tiles past a lit
    junction, or 1 or 2 tiles from another zebra, which leave 16 to 34 units where the longest tram needs 42 (user rule,
    2026-11-20). A zebra beside a stop with no light in reach builds.
  - Inside a zebra means a vehicle part past its arm's line on the zebra, not a part on the tile: a front waiting at
    its line stands on the tile but outside. The walk turn, the fault counts, the let-in, the room checks and a light
    ahead's stop line all read it so. A vehicle already past the line when the walk turn starts drives on through.
  - Art: a lit junction has a post on each arm's kerb corner (on the right of its traffic, the left where vehicles drive
    on the left), with red, amber and green and a small pedestrian head whose green lights for the walk turn and whose
    red lights otherwise. The posts come from Gemini, as code-drawn ones showed blocky at 2x and 4x (2026-10-20): it
    draws the post with every lamp off, and each of the engine's 4 states lights the lamps it finds in the picture by
    palette, a lit lens in one clear colour and, from 2x, a paler pixel where Gemini drew a reflection on the glass
    (backplate and push_button have one, slim none). 2x is cut natively and 4x is it doubled, as all road paint. At
    normal zoom each vehicle lamp is 2 pixels and the lit don't walk a darker red, since one pixel of green lost to the
    pedestrian head's red and the post read red at rest. Shipped: `slim`, a slim grey pole with a narrow black head and
    the pedestrian head on its side, the quietest, 3 pixels wide at normal zoom with its lit lamp the one colour that
    shows. Left as options, drawn only front on: `backplate` (the head on a black backplate with a white rim, whose rim
    reads as a white frame at normal zoom) and `push_button` (a yellow German request box low on the pole, which at
    normal zoom reads as a second amber lamp). The toolbar icon and the cursor are cut from the same picture. A zebra's
    stripes are the junction crosswalks' Gemini paint (`crosswalk_overlay`, look plain) across the middle 3 units of the
    tile, sheared onto the slope on a hillside. Its signs are Gemini's, cut into one sprite per road axis, standing on
    both kerbs. Stripes, signs and posts have native 2x and 4x sprites.
  - Facing (user, 2026-10-22: "they are smart enough to face the right way on both one-way and two-way roads, right?",
    then "let's redraw them with gemini with proper facing"). Each post's vehicle head faces the vehicles coming in by
    its arm, so the camera sees the lamps on the SE and SW arms and the backs on the NE and NW arms, as rail signals do.
    Its pedestrian head faces across its arm toward the far kerb, a quarter turn clockwise from the vehicle head when
    vehicles drive on the right, anticlockwise on the left. An arm no vehicle comes in by, the far end of a one-way
    road, a stub or the map edge, gets a short post with the pedestrian head alone, since walkers still cross it. A tram
    line ending in a half tile beside a junction counts as a way in, since a tram turns round there and comes back. Road
    works beside a junction leave its posts as they are, since they keep the road's one-way state. Gemini drew the slim
    post in 12 views from a code sketch, turned four ways for each driving side and as the walk post (`light_views.py`,
    15 pictures for $1.03). A turned lens cuts 2 pixels wide and 3 tall at 2x, where the front view's was round. The
    light's 64 tick shape check notes which arms have a way in and redraws the junction when that changes, so a one-way
    road built or turned beside it turns its posts within 64 ticks. Built 2026-10-22 (jgrpp 9e1a693), tested in
    `tools/roadlights/` on both driving sides with a `oneway` X: one arm one-way out round a loop, one one-way in from
    it, one a stub beside a tram line's half tile end, where a tram turns round and comes back.
    `art/traffic_lights/facing_*.png` shows them before and after, a column for each driving side.
  - YAPF adds half a tile for a lit junction and an eighth for a zebra, which stops vehicles only for walk turns. Walk zones would later give each stop a precomputed way, which a walk's presses would follow in place of x then y.
  - Built 2026-10-20 (jgrpp 950ae19, reworked in a75cd30). The road toolbar's light button (shortcut L, road and tram
    toolbars) lights a flat plain road with 3 or 4 arms, road and tram bits together, or makes a straight one, flat or
    straight up an inclined slope, a zebra, and a second click takes it off. Never on a stop, level crossing, bridge or
    tunnel end or depot. A light costs a rail signal and goes on the company's own road, a town's or nobody's. The land
    info names it with its builder. A tile that stops being such a road reads as unlit at once and loses its light
    within 64 ticks, so demolishing or cutting the road removes it, and a junction cut to a straight road becomes a
    zebra. Saved per tile in the `RLIT` chunk, `XSLFI_PEEPS` v35. A v34 light loads at rest, its lit crossing as a
    zebra.
