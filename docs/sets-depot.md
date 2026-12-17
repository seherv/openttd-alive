# Depot fuel tank and narrowed depot art

The fuel tank drawn beside every base set depot, and the stock depots cut narrower to make room for it. The user's
picks are recorded in the On the map section of [ui/depot-window.md](ui/depot-window.md). The engine loads both as
`depot_art.grf` at `SPR_DEPOT_ART_BASE`, after `airport_art.grf`, and draws them in `src/depot_look.cpp`.

## Files

- `tools/depot_art/depot_art.py`: `guide` writes the tank's `mockup.png`, `draw <count> <work>` asks Gemini, `cut`
  writes `art/depot_tank/` (`sprites.png`, `sprites.json`, `preview_8x.png`), `narrow` writes `art/depot_narrow/`, and
  `grf` writes `<jgrpp>/media/baseset/depot_art/` and `depot_art.grf`. `--jgrpp <dir>` picks a worktree, `--out <dir>`
  writes elsewhere.
- `tools/depot_art/depot_narrow.py`: decodes OpenGFX from `/usr/share/openttd/baseset` with grfcodec and cuts its depots.
- `art/depot_tank/`: the tank lying along x and along y, from one Gemini picture. `art/depot_narrow/`: the narrowed
  depots and the rail pads, and `preview_3x.png` with every depot and facing beside a full and an empty tank.
- Slots: 0 `tank_x`, 1 `tank_y` (`SPR_DEPOT_FUEL_TANK + Axis`), 2-5 road, 6-9 rail and 10-13 tram by DiagDirection
  (`SPR_DEPOT_NARROW_ROAD`, `_RAIL`, `_TRAM`), 14 `pad_x`, 15 `pad_y` (`SPR_DEPOT_RAIL_PAD + Axis`).

## Regenerate

- Tank: `OPENROUTER_KEY_FILE=~/.openrouter_key uv run tools/depot_art/depot_art.py draw 2 <dir>` writes
  `<dir>/tank_<n>.png` and logs each picture's cost in `<dir>/gemini_ledger.jsonl`. Copy the pick to
  `art/depot_tank/picked.png`, then `cut` and `grf`, and rebuild jgrpp.
- The tank guide (`horizontal`) is a white tank of 3 by 7 units on two saddles with a pump at one end, both ways, sent at
  8x with the airport fuel farm's picture (`art/airport/buildings/picked.png`) as style. The cut's anchor assumes that
  footprint, so if you change `TANK_DEPTH` or `TANK_LENGTH`, redraw.
- Depots: `narrow`, then `grf`. A change to the `Cut` table moves the walls, so update the wall boxes in
  `_narrow_depots` and the tank places in `_pad_tanks` and `TANK_PLACES` to match.

## Tank cut

- The picture holds both views on a flat background. The cut takes the 2 biggest blobs left to right. It samples each
  sprite cell's middle with a median and keeps a pixel where most of the cell is drawn. It quantises to the DOS palette
  (the art slots) and runs grain. A box filter lost the saddles and the pump.
- The tank is cut 20 pixels wide, trimmed to its drawn pixels, and anchored at its footprint's north corner.
- `paint_body` moves every grey of the body onto the company colour ramp (198-205) by brightness, so the palette the
  engine passes paints it. That covers the seams, lid and shaded underside, which at 20 pixels read as stray specks on a
  coloured tank if left grey. The pump (the mid greys joined to its blue-grey screen) and the dark saddles stay grey.

## Narrowed depots

- Each depot drops strips across its long walls (`Band`) and slides the part past each strip back. The near long wall
  then stands at 12 units on every kind, leaving a pad of 3 to 4 units to the tile edge. The far side moves 1 unit in
  on road and rail.
- The road roof is two gabled bays with ridges along the long walls, so each strip is cut at a ridge, where the roof
  stands as high on both edges. The tram roof is flat and the rail roof one gable over the track.
- A pixel's place across the cut is read from its spot along the end wall and its height under the roof (`near()`).
- The far walls seen through the door of SE and SW depots are kept as drawn and moved with the far side.
- Rail depots stand on grass, so `pad_x` and `pad_y` draw concrete from the near wall to the tile edge. Road and tram
  depots stand on concrete already.

## In the game

- The narrowed layouts replace the stock ones only for the base set's look: a rail depot on plain or electrified rail
  with no NewGRF depot sprite (`IsNarrowRailDepot`), a road or tram depot with default graphics drawn from the stock
  road or no-track tram sprites (`NarrowRoadDepotLook`). Every other depot keeps its stock or NewGRF look and draws no
  tank.
- After the sprites load, `UpdateNarrowDepotLooks` checks that each depot's 6 stock sprites still come from the
  OpenGFX file the cut read: `ogfx1_base` for road, rail and ship, `ogfxe_extra` for tram. Another base set, the
  toyland file, a tram set's depot or an Action A swap fails the check, and that depot draws stock with no tank. The
  base set is each player's own setting, so the check affects drawing only.
- The tank sorts in its own 3 by 7 box on the pad, in the half away from the door (`_pad_tanks`). It clears the near
  wall's box and the road lanes at 5 and 9, so a vehicle in the door sorts right.
- Its palette is the owner's colour while `DoesPeepDepotTankHoldFuel` holds, else grey, or white for a grey company.
  `MarkTankDirty` redraws the depot tile whenever the level changes.
- The rail pad is a ground child marked opaque, so it stays drawn when buildings are transparent. Hidden buildings hide
  the tank, transparent ones show it transparent, and it follows the night grade.
- The build pickers draw the same layouts, with a full tank in the company colour.
- On a ship depot the tank lies on the south tile's roof, with its box on the roof above the walls. A bridge over that
  tile hides it, since the lowest bridge a depot allows sits just over the roof.
