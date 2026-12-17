# Day and night

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

Decided long ago as a filter on the peep clock (decided.md). Shaped and agreed 2026-10-29 (user), to be seen before
timetables are judged. Code only, no art and no Gemini (user: "i can't afford gemini for all of that").

## Decided (user, 2026-10-29)

- Clock: the peep clock. Dawn at 6, dusk at 20, full dark 22 to 4, each blend an hour long.
- Look: a colour grade over the whole map at night, blue-grey and darker, never black (the midnight brightness is
  under Built). Snow and water keep a little more light. The GUI is never dimmed.
- Lights: lit windows on houses at night, street lamps along paved roads and at crossings, platforms and depots lit,
  headlights as a small glow on road vehicles and trains. Industries are lit only where they run night shifts.
- Runs on each client only, like walkers, never in game state. A setting turns it off, a slider sets how dark midnight
  gets.
- Not in: any effect on gameplay, shadows, a moving sun.
- A new game starts at 7:00 on the peep clock (user, 2026-10-30), not at midnight. Built in world step 4 (jgrpp
  3ffbd6632e, `PEEP_NEW_GAME_TICKS`).

## How, code only

- The grade is a pass over the viewport pixels after drawing in the 32bpp blitter, each pixel pulled toward the night
  colour by the clock. The 8bpp path gets a remapped palette.
- Lit windows need no window positions: a house tile at night gets a few 2 by 2 warm dots inside its sprite's outline
  above ground, picked from the tile hash so they never flicker, masked by the sprite's alpha. Count tuned per zone.
- Street lamps are the road set's existing light posts plus a glow disc drawn by code at the post. Platforms and depots
  get the same disc. Headlights are a soft additive disc ahead of a moving vehicle.
- Industries keep the base set's animated palette lights, night-shift ones add discs.

Build: step 1 the clock, the grade, the setting and slider. Step 2 the lights.

## Look (user, 2026-10-30)

- The step 2 lights read fake (user: "the lights have heavy halos and the entire thing looks very fake"). Mockups:
  `art/night/look_options_near.png` and `look_options_far.png`, panels 1 softer halos, 2 lit ground, 3 lit ground
  darker.
- Default is 2, lit ground: a lamp shows the daytime colour of what it lights, tinted warm, and adds no haze to the air.
  Each lamp gets a small crisp head and a flat oval pool on the ground at the foot of its post, about 36 by 18 pixels at
  1x and half that at 2x out. Platform, stop and vehicle glows tighten the same way.
- 3 stays as a second look to try (user: "id like to play a bit with both"): the same lights with a deeper dark around
  them. "Brightness at midnight" near 40% may already give it, otherwise it gets its own option. The mockup's 3 also
  dims the signs, which the game never does.
- Lit windows sit on the houses' own panes instead of dots in a wall band.

## Built

- Step 1 built 2026-10-29 (jgrpp 09e3bbf389 on branch `night`, not yet in `peeps`): `night_grade.{h,cpp}` reads the peep
  clock minute (`peeps_night <minute>` overrides it for shots) and turns it into one of 64 night levels. The dark
  reaches 0.7 at 21:00 and 6:00 and full at 22:00 and 4:00, so each blend's first hour carries most of it.
- The pass runs at the top of `ViewportDoDrawPhase2`, on the render workers, after the sprites and before overlays,
  route paths, signs and strings. Every window's view of the map is graded (`Viewport::night_grade`), the vehicle,
  town, industry, waypoint and news windows' too (user, 2026-11-12). Screenshots, the smallmap and the GUI stay as
  drawn. A grade change redraws the graded views only.
- Per blitter: 32bpp grades in SSE2. 32bpp-anim also dims animated colours through their anim buffer brightness, so
  palette animation keeps them dim. 40bpp-anim (OpenGL) turns each palette pixel into its graded RGB and clears its
  index. Refinery fire, radio mast and lighthouse colours stay lit in both anim blitters, plain 32bpp dims them. 8bpp
  remaps the palette to the nearest graded colours, so its water stops rippling at night and turns violet-grey (said
  in the setting's help).
- Settings on the Graphics page, client only and never saved in a game: "Day and night" (on) and "Brightness at
  midnight" (`gui.midnight_brightness`, 30% to 80% in steps of 5, default 65%). The brightness is the standard number
  control, not a slider widget. The default was 55% until 2026-11-12, when the user found the dark made building hard.
  The key changed with it, so configs that saved 55% take the new default.
- Frame cost, frame rate window "Viewport drawing" with the whole 1920x1200 view redrawn every frame on
  `ai4sets.sav`: 32bpp-sse2-anim adds 0.9 ms over land and 0.5 to 0.7 ms over the lake town. 40bpp-anim (OpenGL on
  llvmpipe) adds 1.5 ms over the lake. The CPU summed over the workers is about 1.6 ns a pixel at 32bpp.
- Tests: `regress.sh` with `SYNC_CLIENT_DISPLAY`, sync 2 months match, play 6 months ok. Bench alone 5.10 s against
  stock 3.08 s, inside the peeps build's usual 4.9 to 5.4 s. Shots: `art/night/grade_noon.png`, `grade_dusk.png`
  (20:30), `grade_midnight.png`, `grade_dawn.png` (6:30).
- Open after step 1: viewport, zoomed and world screenshots render in daylight. Snow is untested.
- Step 2, the lights, built 2026-10-29 (jgrpp b732ca6f48 and 209a76b1a7 on branch `night`, in
  `night_lights.{h,cpp}`). They are drawn on the render workers right after the grade, from lists the main thread fills
  while it collects sprites, so they never touch game state. Up to Out4x the map gets glows, and up to Out2x it gets
  windows.
- Lit windows fade in with the lamps over the first 60% of the dark. Step 3 moved them onto the panes.
- Houses go dark through the night: from 20:00 to 7:00 a fifth stay lit all night. The rest go to bed between 22:30
  and 2:00, and a third of those wake from 5:00. A quarter of the windows go out one room at a time from 21:30.
  Night-shift houses stay lit. Windows switch on the half hour, which redraws the views.
- Glows are kept off animated pixels, so water and palette lights stay as graded. Step 3 made them pools of lit ground.
  Kinds:
  - Warm pools at street lamps, passage lamps, a junction's light posts and crossings. Only street and passage lamps
    get heads. A passage lamp's bulb is its cream lantern glass, which the street lamps' yellow test misses.
  - Cool pools at rail platforms, road stops and rail depot doors.
  - A short warm cone ahead of a running front road vehicle or train, on the last car of a train backing up. Stopped,
    crashed and hidden vehicles show none. The redraw margin for it applies only while the grade is on.
  - Cool pools on every other tile of a hospital whose store has night jobs.
  - Warm pools on each tile of a lit house or store (user, 2026-11-12: houses should give some light), 40 by 20 at 1x
    and peak 0.7, centred at (10, 10) in the tile, so the yard and the foot of the walls light. Houses keep their
    windows' bedtimes and stores a house's evening. They need no glass in the art, and show out to Out4x, where the
    windows stop at Out2x. Ground with nobody in it (parks, backyards, allotments, pitches) gets none, nor does a 2x2
    building's north tile, whose pool would end up halfway up the walls.
- A glow reaches past its tile's own redraw, so `ProcessWalkMarks` redraws the glow reach around each tile a map
  setter marked: roads, roadside, road lights, depots and stations.
- Step 1's open points, done in step 2:
  - Selection and tool highlights (cursor tiles, drag boxes, catchment, walk-zone coverage) are collected aside at night
    and drawn after the grade and the lights, at full colour. They now also draw over the buildings in front of them
    (`art/night/lights_selection_midnight.png`).
  - Water at midnight is a step darker but still lighter than land. The grade's blue is (0.2, 0.35, 0.5), and animated
    colours keep less light.
- `peeps_night lights <on | off>` hides the lights over the grade, for timing and comparison shots.
- Step 2's frame cost, the whole 1920x1200 view of Pradingtown (3,820 people) at 2x in at midnight, frame rate window
  "Viewport drawing", 128-frame averages over 6 lights on/off pairs, with other sessions' tests loading the PC (load 6 to 18).
  32bpp-sse2-anim, two runs: 3.68 ms on against 2.87 ms off, and 3.35 to 3.59 against 2.64 to 2.75 for the steady
  pairs, so the lights add 0.7 to 1.0 ms. 40bpp-anim (OpenGL on llvmpipe): 4.02 ms against 3.44 ms, about 0.6 ms. Both
  are under the 1.5 ms budget. At Out4x, with five towns in view, 32bpp adds 0.2 to 0.3 ms.
- Shots, 32bpp at midnight: `art/night/lights_town_midnight.png`, `lights_station_midnight.png`,
  `lights_road_midnight.png` (a train's headlight) and `lights_hospital_midnight.png`. `lights_town_dusk.png` is
  20:30, with the lamps half faded in. `lights_town_midnight_40bpp.png` matches its 32bpp twin.
- Open after step 2:
  - 8bpp gets windows but no glows, and its windows switch on at half fade instead of fading.
  - Only City-look hospitals have night jobs, and `ai4sets.sav` has none, so the shots founded one with
    `peeps_foundstore`.
  - 40bpp under Xvfb needs a build with `GL_ALLOW_SOFTWARE_RENDERER` defined, since llvmpipe is refused otherwise.
- Step 3, the lit-ground look, built 2026-10-30 (jgrpp 7fb8f2ca20 and 259ad8985f, in `peeps`). Shots at midnight:
  `art/night/look2_near.png` (2x in), `look2_far.png` (1x), `look2_darker_near.png` (brightness 40%), and
  `look2_dusk.png` (20:30).
- A pool lights the graded ground back toward its own day colour: the viewport saves each pool's pixels before the
  grade, and after it a pixel becomes graded × (1 − a) + day × tint × 0.95 × a, with a = peak × level / 4 × fade.
  The level is (1 − d²)^0.9 in quarters, rounded up or down per game pixel by a hashed grain threshold, so a pool
  steps down in 4 dithered rings like the base set's ground, in blocks of screen pixels when zoomed in.
  Pools of one kind are applied together, so a part redraw lights a pixel within 1 per channel of a whole one.
  Sizes at 2x in:
  - Lamp: 72 by 36, peak 0.75, warm (1, 0.82, 0.55), under the bulb at the post's foot.
  - Platform and road stop 64 by 32, depot door 40 by 20, both cool at peak 0.7.
  - Headlight 32 by 16 at 0.8, night shift 56 by 28 at 0.65.
- Lamp heads: a street lamp's bulb pixels, found once per sprite, light up, and a head drawn in game pixels sits over
  them, a plus 3 game pixels across with a pale core and warmer arms (1 pixel at 2x out). A head pixel shows where no
  sprite drawn after the lamp covers it: the lamp's draw marks the pixel's alpha, which any later draw resets, even one
  in the same colour. The head stays inside the lamp sprite's box, so any redraw that touches it also draws the lamp. Animated
  colours never count as bulb.
- Windows sit on the house sprite's own glass, found once per sprite and cached until the sprites reload. Glass is
  the base palette's violet ramp in 8bpp sprites or a cool blue grey in 32bpp ones. Each pane is a room, and a pane over
  12 pixels splits into 4 by 4 cells. The zone count, the bedtimes and the early rooms are step 2's, now per room. A
  lit pixel shows only where its sprite still shows after the nearer sprites draw.
- Darker look: "Brightness at midnight" at 40% gives the mockup's panel 3 (`look2_darker_near.png`), so it needs no
  option of its own. The signs keep full colour at any brightness.
- Frame cost, step 2's method at load 4 to 6, 32bpp-sse2-anim, on 7fb8f2ca20: the lights add 0.8 and 1.2 ms in two
  runs, against 0.9 ms for step 2's lights run between them. 40bpp-anim (OpenGL on llvmpipe) gives the same picture as 32bpp, with
  under 0.01% of pixels apart by more than 8.
- Tests on `peeps` b0598e46c4: `regress.sh` with `SYNC_CLIENT_DISPLAY`, sync 2 months ok, play 6 months ok, bench
  10.2 s against stock 4.4 s under load. A line's legs still draw at full colour over the grade.
- Passage lamps built 2026-11-12 (jgrpp ca65306f54): a walk passage's lamp gets a head and a lamp pool at its foot,
  which follows the plot's shape, plaza or winding. Clearing a passage plot redraws the next one along its axis, since
  that one's lamp can move. These lamps follow structures transparency, not houses. A head on a lamp narrower than the
  head shrinks to fit inside it. Shot: `art/night/passage_lamp_midnight.png` (2x in).
- Grain pools built 2026-11-12 (jgrpp 270d9cbfad): the user found the lamp light too local and too smooth beside the
  base set's dithered art, and picked from three looks shot at midnight (`art/night/lamp_looks.png` at 2x in and 1x,
  `lamp_looks_detail.png` for one lamp): grain steps for every pool kind, the plus head, and a lamp pool twice as wide
  at a lower peak. Drawing floors each pool's point to the game pixel grid, since a lamp's pool, placed under its bulb,
  sat half a game pixel off the ground's pixels. Frame cost by the tune's method, 6 pairs each: all lights add 1.2 ms
  at 1x and 1.3 to 1.6 ms at 2x in, against 0.9 and 1.0 ms for the play build (a7c80ce7b8) in the same runs.
- Open after step 3: 8bpp finds heads by colour only, since it has no alpha. The first view of a house or lamp
  sprite finds its glass and bulbs on the main thread, and a zoom or blitter change clears that cache. Left as is,
  since it costs once per sprite and showed no stall.
- Tune built 2026-11-12 (jgrpp 823b1808a9, in `peeps`): every window's view graded, midnight brightness 65% by default, and
  house and store pools (`art/night/tune_town_midnight.png`, 1:58 with a town window open). The pool save and
  relight run in SSE2 and give the same values as the scalar loops, checked on 16 million random pixels. In a profile of the render they fell from 10.7% to 3.8% and from 9.3% to 2.3%.
- Tune frame cost, `peeps_walkers bench` over the whole 1920x1200 view of Pradingtown at 1x at midnight, lights on
  minus off, 11 pairs of 120 frames on 32bpp-sse2-anim: all lights add 1.0 ms, against 0.9 ms for step 3's lights in
  the same runs. Single pairs scatter by about 0.8 ms under other sessions' load. The scalar build with house pools
  added 2.2 ms. At Out2x the lights add 0.2 to 0.5 ms.
