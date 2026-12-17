# Water dredging code

The engine side of dredging, step 5c of [design/water-depth.md](design/water-depth.md), "A priced" with the depth list
in its Round 3. A company drags over water, picks a depth and its price from a list at the cursor, and the water is that
deep at once. Read before changing `src/peeps/peep_dredge.*`, the dredging tool or its list.

## Files

- `peeps/peep_dredge.h`: the target limits, `PeepDredgeCounts`, the count and price helpers.
- `peeps/peep_dredge.cpp`: the area count, the price, the company's ships need and `CmdDredgeWater`.
- `peeps/peep_dredge_cmd.h`: `CmdDredgeWater`, registered as `Commands::DredgeWater` after `RemoveDockPieces`.
- `peeps/peep_dredge_console.cpp`: the `peeps_dredge` test command ([test-commands.md](test-commands.md)).
- `dock_gui.cpp`: the toolbar button, the drag and the depth list (`ShowDredgeList`, `DropDownDredgeRow`).
- No game state is kept: the depth lives in the water depth array ([water-depth-code.md](water-depth-code.md)).

## The command

- `CmdDredgeWater(tile, start_tile, target)` takes an area and a target in decimetres. It is an ordinary command, as
  `CmdLevelLand` is: test and execution both charge the same price, so the estimate is the charge and the stock money
  check and cost text apply.
- Targets are multiples of 5 dm (`DREDGE_TARGET_STEP`) up to 145 dm (`DREDGE_TARGET_MAX`), the big tanker's 14 m
  loaded draft plus the 0.5 m under its keel. Anything else is a plain command error (`IsDredgeTarget`).
- `CountDredgeArea` walks the area once and counts the tiles the company may dig by their depth: plain water
  (`IsWaterTile`: sea, canal or river, not docks, locks, depots, buoys or shores) shallower than 14.5 m, and no canal of
  another company. A canal of nobody's is free to dig. The tile walk has no size cap, since the terraform limit bounds
  what one command changes.
- Refusals, in order: no plain water in the area, then with nothing to dig a foreign canal gives the stock "owned by"
  error and else "nothing shallower than that", then the terraform limit.
- Each tile dug counts once against the company's terraform limit (`terraform_limit`), as `CmdTerraformLand` counts its
  tiles, and the command refuses whole with `STR_ERROR_TERRAFORM_LIMIT_REACHED` when the limit is short. So the list's
  price is always the whole area or nothing.
- Execution sets each counted tile shallower than the target to the target through `ChangeWaterDepth`, then takes the
  tiles off the limit.
- Then every loading ship with a load cap is marked `load_cap_stale`, so its next loading step works the cap out at
  the new depth. Deeper water only lifts a cap, and every client marks the same ships, so it stays in sync.

## Price

- A metre on a tile costs a quarter of a canal tile, since a canal is dug 4 m deep: `_price[Price::BuildCanal]` times
  the decimetres dug over 40. At base prices a canal is 5,000, so a metre is 1,250 and a 20 tile lane dug 5 m deeper is
  125,000, as much as 25 canal tiles.
- `PeepDredgeAreaPrice(counts, target)` sums the decimetres each tile shallower than the target needs and prices them
  at once, so rounding happens once and round figures stay round. The command and the list both price through it, so a
  row charges what it shows.
- Lowering a flat tile one land level costs 4 corners at `Price::Terraform` 250, so 1,000. A metre of water costs more
  than a whole land level, as the user agreed.
- It is a Construction expense paid once at execution. Dredged water stays deep and nothing pays back.

## The list

- The waterways toolbar's dredge button (`WID_DT_DREDGE`, after Remove) drags an area like the land tools
  (`DDSP_DREDGE_WATER`, `VPM_X_AND_Y`). Its icon is `SPR_PORT_ICON_DREDGE` in `port_art.grf`, and the depth view shows
  while the tool is in hand (`DepthViewWanted`).
- On release `ShowDredgeList` counts the area for the local company and opens a stock dropdown at the cursor: a header
  "Dredge N tiles to" with the area's diggable tiles, a divider, then one row per target.
- Rows are each whole metre deeper than the shallowest counted tile up to 14 m, then 14.5 m (`DredgeListTargets`).
  Every row digs at least that shallowest tile, so none is empty.
- "your ships" marks the row of `PeepCompanyShipsNeed`: the deepest loaded need (`ShipEngineDepthNeed`, the loaded draft
  plus 0.5 m) of the company's ships, company vans left out, rounded up to the 0.5 m step. A need that is no whole metre
  gets its own row. A company with no ships has no mark.
- The dragged area stays outlined while the list is open, so the player sees what the rows price. `HoldDredgeArea` sets
  `_thd.freeze`, as the join station window does, and lets go when the list or the toolbar closes.
- `DropDownDredgeRow` draws the depth and the price right aligned and the mark in columns as wide as the widest row's. A
  row costing more than `GetAvailableMoney` or digging more tiles than the terraform limit has left is masked, the stock
  greyed and unselectable row.
- A pick posts `CmdDredgeWater` for the dragged area (`dredge_area` on the toolbar) with the row's target. Escape or a
  click elsewhere closes the list and posts nothing. Escape drops the tool too (`OnPlaceObjectAbort`). A viewport click
  reaches the tool before the list loses focus, so `OnPlaceObject` only closes the list then, with no new drag.
  `OnDropdownClose` keeps the dredge button lowered, since the tool stays in hand.
- The list opens where the drag ended, under the cursor sprite as a tooltip does, or over it at the screen's foot.
  `ShowDropDownListAt` takes a rect in its parent's coordinates, so the cursor is moved into the toolbar's. It opens
  with `DropDownOption::Released`, since the button is already up: a stock list starts in drag mode and would pick the
  row under the cursor on its first mouse loop, so a flick on release could buy a depth nobody chose.
- The header counts every tile the area may dig, the last row's. A shallower row digs fewer. The list is built once, so
  a month's inflation or a neighbour's dig while it is open changes the charge from the row, as any stock estimate.
- A drag where no row would dig anything posts the command at once at 14.5 m, so its refusal says why.
- The list reads game state for display only. One walk of the area and one of the ships, so a drag across a 1024 map
  opens it at once.

## Save

- Nothing is saved.

## Tests

- `tools/shipdepth/run.sh <dir> 12 dredge` runs the dredge scene (`dredge_steps.sh`) with an idle second company.
  `dredge_check.py` checks the refusals and that they charge nothing (land, already deep, off the step, past the cap,
  the other company's canal, the terraform limit, no money), that lane A through the 9 m quay's 7 m ring is at its
  target at once for its list price, its money drop and 4 tiles off the limit, that its capped freighters load full
  after, that lane C is dug at the same tile price once the money comes, and that the month 4 save reloads lane A deep.
- The scene's month 3 step digs a ring round a capped freighter loading at `DigQuay`. `dredge_check.py` fails unless
  the freighter lists capped part full before the dig and leaves full after it (`ring.txt`).
- `tools/shipdepth/dredge_ui.py` drives the tool through the GUI on that scene's month 4 save as the ShipDepth company:
  a lane picked from the list, Escape, a click elsewhere, land and water mixed, one tile, a dock with water round it,
  the dock alone, the whole map at 8x out and a broke company's greyed rows. It logs `peeps_dredge info` and the
  dragged depths before and after each and shoots what each opened.
