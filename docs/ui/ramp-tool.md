# Ramp tool (2026-12-16, built)

Reopens "hand-built, no template tool" of 2026-10-29 ([motorway-interchanges.md](../design/motorway-interchanges.md)).
The user was never sure how to turn a road beside a motorway into an exit, and asked to discuss "the entire thing"
(user, 2026-12-16: "i wouldn't mind revisiting the exchange tool honestly. or at least some way of making this more
usable. ghosts always make things more usable").

**Agreed** (user, 2026-12-16: "ramp drag plus corner clicks, and yes cut the road"): directions 1 and 2 below, and an
exit cuts a road that runs past. Direction 3 is out.

## What was wrong

Seen in the game on 2026-12-16, build 33b120976d:

- A road running past the motorway, dragged onto it, ghosts as a small gap in the guardrail under the white borders.
  Nothing says it is a ramp, or that an exit lane needs the road to start at that tile.
- An exit lane needs its drags in one order: the road cut behind, 3 straight tiles alongside, the ramp drag last.
- A road dragged across a motorway ghosts no bridge, so the tiles over the motorway stay empty.
- Both carriageways light up green on every tile that can take a ramp, with no words.
- A diamond over a standing motorway took 17 drags: the crossing road, then 4 a slip.

## Directions offered

1. Ramp drag. One Ramp button. A drag from the motorway to a road is an exit, from a road to the motorway an entry.
   The ghost shows the whole slip with its lane, arrows and one-way, and the tool finds the way between. A diamond is
   5 drags.
2. Corner clicks, on top of 1. With the same button, point where a road bridges a motorway and the ghost shows a slip in
   each of the four corners. A click builds the one pointed at, Ctrl and a click every one that fits.
3. Whole interchange placed in one click, with its bridge. The plain diamond needs 13 by 6 free flat tiles.

Claude's pick: 1, then 2 with the same slip command behind it. 3 goes against "building exchanges is part of the fun"
and the airport tool's "no ready-made layouts" ([airport-tool.md](airport-tool.md)).

## Rules

- A road that runs past is cut behind the exit. The ghost marks the cut tile red and the label says so. Ctrl keeps
  the road whole and builds the square ramp.
- Where an exit lane does not fit, the ghost shows the square ramp and the label gives the reason.
- The ghost also shows the bridge of a road dragged across a motorway.
- The green marks move from the Road tool to the Ramp button, and go while a ghost shows a ramp, since they would
  cover its slip. A ramp made by a plain road drag keeps working.
- Loops for a cloverleaf or a trumpet, and slips between two motorways, stay hand-built at first.

## Blueprint

Words: the **join** is the motorway tile the ramp leaves or enters. `side` points from it to the slip. `out` is the way
the slip runs on alongside: the carriageway's flow on an exit, against it on an entry. S(k) is the slip's tile k steps
`out` from its first, beside the join. T is the road tile asked for, at `along` tiles `out` from S(0), in `row` 1
beside the motorway or further off. A **lane** is a ramp that leaves at a slant: S(0) bends, S(1) to S(3) run straight
beside the motorway, and all of it is one-way. A **square ramp** goes straight away from the join, two-way.

### Cases

Exit and entry mirror each other, and each row holds for both axes, both carriageways and both flows. The test
runs every row as exit along X and entry along Y, and rows 1, 4 and 7 in all 8 turns.

| # | What is dragged | What is built |
|---|---|---|
| 1 | Row 1, a road running past both ways | Lane on the road itself, S(-1) cleared |
| 2 | As 1, with a junction at S(-1) | Lane, the junction loses only its arm toward S(0) |
| 3 | Row 1, a road whose end is S(0), or that starts up to 4 tiles on | Lane, nothing cut, free land filled |
| 4 | T in row 2 or more, its road alongside | Lane, then a step out to T, which becomes a junction |
| 5 | T in row 2 or more, its road pointing at the motorway | Lane, then head-on into the road's open end |
| 6 | Row 1, a road pointing at the motorway | Lane slid back so S(4) is T |
| 7 | T on the road of a bridge over the motorway, or the bridge head | Lane to the first road tile past the head |
| 8 | T behind the pressed tile | The join slides back, up to 12 tiles, until T lies ahead |
| 9 | Pressed tile too near a bridge, ramp or bend | The join slides to the nearest tile that fits, back first, over the motorway's bridges but never past its end |
| 10 | Row 1, the cut would strand a road (see Stranded) | The join slides to a lane that cuts nothing, else square |
| 11 | No join in reach fits a lane (house, slope, water, rail, stop, lights, tram) | Square ramp, reason in label |
| 12 | A town's or rival's road in the lane's way | Square ramp, reason in label |
| 13 | Ctrl held | Square ramp at the pressed tile or the nearest that fits, nothing cut. It runs to T either way along |
| 14 | Another carriageway between the pressed tile and T | The join is taken on the last carriageway before T |
| 15 | Lone one-way carriageway | The edge on T's side |
| 16 | Neither fits, such as an own road that runs one-way against the lane | Nothing, the tile that stops it red, reason in label |
| 17 | Both ends motorway, or neither | Nothing, the label says what to drag |
| 18 | A vehicle on a tile the ramp changes | Ghost as without it. The build is refused whole, "vehicle in the way" |
| 19 | Too little money | Refused whole |
| 20 | Corner click, 4 free corners | The pointed corner's lane, the other 3 fainter, Ctrl all 4 |
| 21 | Corner click, some corners built or blocked | Ctrl the rest. The pointed one built or blocked: only the others, fainter, and the reason |
| 22 | Corner click over a lone carriageway | Only the 2 corners on its driving side |
| 23 | Pointing where no road bridges the motorway | No ghost, a click says to drag |
| 24 | Row 1, a side road, depot or bend at S(1) to S(3), or road works, lights or a tram on them | As row 9 |
| 25 | Row 1, S(-1) a bridge head, stop, rail crossing, lit junction or diagonal piece | As row 9 |
| 26 | T behind a road that crosses the way | The ramp joins that road's first junction on the way to T |
| 27 | Pressed on a standing square ramp whose road runs past | It becomes a lane, nothing else is built |
| 28 | T's road is a town's or rival's | Lane. One-way ends at T, so their road is never touched but for T's arm |
| 29 | Entry at the T of a standing exit | Lane. T's own road stayed two-way, so it takes both |
| 30 | Corner click, the crossing road one-way past the head (two bridges side by side) | T is its first two-way tile out, up to 8 tiles |
| 31 | Corner click, a wide median with a bridge over each carriageway | Both bridges are one crossing, 4 corners |
| 32 | Corner click, no road runs on past a head | That head's 2 corners blocked, reason |
| 33 | A plain road dragged across a motorway | The bridge is in the ghost |
| 34 | The button held still on one tile, or a drag brought back to its first | As a corner click there |
| 35 | The Ramp button on the motorway's own toolbar | It builds with the road type of the last ordinary road toolbar open, else the plain road, else the first on sale |
| 36 | The cursor leaves the map or goes over a window | No ghost and no label, letting go there builds nothing |

**Stranded**: a cut would leave something with no road out. The road is followed from S(0) both ways, up to 64 tiles. No
cut where the part behind reaches a stop, a depot or the motorway before any junction, or where only the part behind
reaches a junction. A road that just ends behind is cut.

Left out, each for a reason: diagonal motorway (ramps are refused there today), a slip across another road, rail or
water (a drag by hand bridges them), loops and slips between two motorways (stay hand-built, see Rules), corner clicks
where the motorway bridges the road or in tunnels (the drag covers them), the scenario editor and tram toolbars (no
Ramp button).

### Parts

- **Trial** (`RoadBuildTrial`, road_cmd.cpp). Owns laying tiles on the map and putting them back. New: trials nest, road
  removal writes in one, and a trial can be told to see no vehicles, which holds for the trials inside it.
  - An inner trial puts its tiles back, unless the command calls `KeepForOuter` on success. Then the outer one owns them.
  - The first refusal is kept, so a join tried and dropped leaves one. The ghost reads the choice's refusal instead.
  - No trial is open while a command executes. A compound command opens one to test itself first, with the town rating
    in test mode, and closes it before its first write.
  - A bridge is written in the trial too, both heads and the middle.
  - Closing a trial also forgets the objects its test noted as cleared, or the build takes their tiles as free.
- **Ramp plan** (`motorway_ramp.cpp`, `PlanRamp(join, T, entry, square, rt)`). Owns which tiles a ramp takes: the cut, the
  lane, the way to T and the tile the slip leads to. Checks each lane condition and names the one that fails. Reads the
  map, writes nothing.
- **Ramp command** (`CmdBuildRamp`, the plan's inputs as its parameters). Owns the order of the steps. Each step is the
  real road command on one tile, and the first that fails refuses the whole ramp. Never picks a join and never falls
  back to a square ramp.
- **Crossing** (`FindRampCrossing`, `RampCornerAt`, `RoadPastBridgeHead`). Owns which bridge a spot means (the nearest
  motorway tile under one, up to 5 tiles off), which corner, and T past a head, which a drag onto a bridge reads too.
- **Crossing command** (`CmdBuildCrossingRamps(spot, rt, corners)`). Gives each corner asked its join, the way the
  ghost did with vehicles unseen, then runs the ramp command for each. One corner that fails refuses all.
- **Chooser** (`ChooseRamp(pressed, T, rt, ctrl)`, client only). Owns the slide along the carriageway, the snap across the
  carriageways or off a bridge head, and lane or square. Asks the ramp command's trial, never its own rules. It sees no
  vehicles and no money, so a try only fails for what the place is like.
- **Ghost** (a ramp kind in `drag_ghost`). Owns the sprites, the tile marks and the label of the choice.
  - A corner hover runs two trials: the pointed corner alone, then every corner. What only the second adds, on tiles
    the first leaves free, draws fainter (`GhostRule::Offered`).
  - While the tool's label shows, the map's own tooltips (town names, stations, the link overlay) stay closed, since
    they share one tooltip window (`IsMeasurementNoteShown`).
- **Toolbar** (road_gui.cpp). Owns the button (hotkey J), hover or drag, the road type, and posts the ghost's choice,
  never a fresh one. A refused choice is posted too, so the error window names the reason.

### Joins

| Where | Owner | Why both sides agree |
|---|---|---|
| Ghost and build | Ramp command | The ghost is the command's test run with its tiles left on the map until captured |
| Price shown and paid | Ramp command | Same steps in the same order, each tile's price read after the steps before it |
| Join and S(0) | Ramp command | S(0) gets its bits first, then the join its side arm through the ordinary ramp rule |
| S(0) and the road cut behind | Ramp plan | One cut entry takes S(0)'s arm and S(-1)'s arm or tile together |
| Lane and the peel look | `MotorwayPeelOut` | After the steps the trial map is asked. No peel, no lane: the command fails |
| One-way of the slip | `RampOneWays` (motorway.cpp) | The walk a road drag uses, from S(1) up to T, a junction or another owner's road, at least to S(3) |
| One-way and a later plain drag | `PeelOneWaysAfterDrag` | A slip that peels already grows to its first junction when the drag lays some of its straights, and stays when a drag only joins or crosses it |
| Bridge to T, drag and corner | `RoadPastBridgeHead` | Both call it. Their joins differ, since a drag starts at the pressed tile |
| S(3) and the way to T | Ramp plan | The way starts as S(4), so S(1) to S(3) stay straight |
| The way and T | Road command | T takes an arm by the ordinary rule, which refuses a one-way or a bridge head |
| Two corners at one T | Crossing command | Corners run one after another on one map, so the second sees the first |
| Choice shown and posted | Ghost | The toolbar posts the ghost's stored choice. The command tests it again |

### Data

| Part | Must tell apart | Reads |
|---|---|---|
| Ramp command | join, T, 2 ways, lane or square, road type | 5 parameters, 1 each |
| Crossing command | which of 4 corners, 16 sets | 4 bits |
| Tile marks | join and T (white), cut (red wash), refused (red border, wins over white), none | an enum of 4 |
| Label, drag | exit or entry; lane, cut lane, square by Ctrl, square with reason, refused, what to drag | the choice: 2 ways, 6 states, a reason |
| Label, corner | exit or entry, or Ctrl's count; free, built, blocked with reason, no bridge | 2 ways or a count of 1 to 4, 4 states, a reason |

A corner counts as built when a ramp on its side of the bridge, up to 32 tiles off, leads to its T or to the first
junction along T's road. Too little money shows in no ghost, as with every other build tool: the click says so.

The way to T is a search over tiles ahead (`out` or `side`, never back), each free for road by the road command's own
test. Fewest new tiles win, then fewest bends, then the earliest turn. It ends at T from any side, or head-on at the open
end of T's road, if that end is within 32 tiles of T. It reaches 48 tiles along the motorway and 48 away from it.

The search runs from the goal back, so one table of bends per goal serves every join a drag slides over, and each tile is
asked once (`RampSearchHold`, held while the map stays as it is). Without it a drag with no way through took 54 ms.

### Invariants

| Holds in every row | Check |
|---|---|
| A test run leaves the map as it was | whole-map digest before and after, `peeps_ramp check` |
| The trial's tiles are the built tiles, and the prices match | road bits, one-way, type and owner compared |
| A lane peels its way | `MotorwayPeelOut(join) == out` after the build |
| Every planned tile came out | each tile of the plan holds its bits and its one-way after the build, the cut none |
| A refusal builds nothing and costs nothing | digest and money after each refused row |
| Ramps nearby still peel | `MotorwayPeelOut` of every ramp on the map before and after |
| The road counts stay right | the company's road counts against a recount |
| The slip drives | `ramp_show/drive.sh`: buses tour interchanges joined only by the motorway, rows 1, 4, 5, 6, 7, 13, 20 and 28 on both axes. Rows 7 and 20 share T both ways at the middle one, as row 29 |
| A road cut is never stranded | row 10 by a dead end, a stop, a depot and an earlier exit's slip |
| Both sides of a network game agree | `regress.sh` sync with ramps built by a client |
| The ghost keeps up | under 5 ms for a corner ghost and 10 ms for a drag's slide on a 1024 map |

### Skeleton

1. The trial's three changes, the plan, both commands and the chooser, with `peeps_ramp` on the console. One script
   builds every row above in one scene, checks the table's invariants and shoots a sheet.
2. The ghost kind, the marks, the label and the button with a stand-in icon. Every row again by mouse.
3. The icon and cursor, the words, the green marks on the Ramp button.
4. The bridge in the plain road drag's ghost.

## Icon

A motorway running straight up the button, and a slip road that forks off it to the right. It carries no arrow: blind
readers took a first shape with an arrow head for a one-way sign, and the one-way button sits beside it.
`tools/roadset/ramp_icon.py` draws the shape, gives it the toolbar greys and their grain, and `motorway_grf.py` puts the
icon and its cursor at the end of `motorway.grf` (`SPR_IMG_MOTORWAY_RAMP`, `SPR_CURSOR_MOTORWAY_RAMP`).

Gemini drew its surface (2026-12-16), the fourth of four restyles. It added a white edge line that bends off the motorway
into the slip. At game size two blind readers both named it a fork or a slip road, at 3 of 5, the top score either gave
on that sheet. The third restyle keeps the plain guide's dashes and sat better beside the stock icons (4 of 5, against
3 for the pick and 2 for the plain guide), but the guide's shape had read at 2 and 3. For another look, run `restyle`,
copy the pick to `art/motorway/icons/restyle.png`, then run `cut` and `motorway_grf.py`.
