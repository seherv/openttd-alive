# Bridges

- Decided (user, 2026-12-15): the bridge window is back with all 13 of the base game's looks, and none limits speed.
  "I realize now that I only disliked their weird speed limitations, and now I miss their art." This replaces the
  single bridge per span of 2026-10-29, which had cut the list to a concrete beam and a grey suspension bridge.
- A bridge is picked for its look alone, so every type (`_orig_bridge` in `table/bridge_land.h`) has:
  - no speed limit, `speed` 0xFFFF, the value a NewGRF's speed 0 becomes. The window, tile info and the train lookahead
    read it as no limit. A road vehicle's doubled limit wraps to 65534 in `VehicleEnterTileState`, far above any
    vehicle. Types are not saved, so the limited bridges of an old save lose their limit on load.
  - the wooden bridge's price, multiplier 80, €300 a tile at medium costs at any length, ends included.
  - no start year.
- Lengths in middle tiles, so each look keeps to spans it suits:

  | Look | Middle tiles |
  |---|---|
  | Wooden | any |
  | Concrete beam | 0 to 8 |
  | Steel arch | 0 to 5 |
  | Steel girder | 0 to 2 |
  | Suspension, 3 colours | 3 and up |
  | Cantilever, 3 colours | 3 to 9 |
  | Tubular, 3 colours | 2 and up |

  `max_bridge_length` caps them all.
- The window (`bridge_gui.cpp`) opens after a drag for a new bridge, or at one click on either end of a built one to
  change its look. The click is the base game's, and the user prefers it to a drag (2026-12-15). The window lists each
  look that spans the bridge, always in the same order, with no scrollbar. A game window too short for one column gets
  two or more. It has no sort row, since price and speed are equal, and the title shows the one price that building
  charges. Looks of one shape are named by colour ("Suspension, rust"). Keys 1 to 9 pick a row. Ctrl with the drag or
  click repeats the last pick with no window, when that look spans the bridge, and the toolbar's bridge button says so
  in its tooltip. Shift estimates.
- What the game builds without a pick takes the plain bridge (`GetPlainBridgeType`), the concrete beam up to 8 middle
  tiles and the grey concrete suspension past that: every town's bridge, PeepsAI's, and the bridge a road drag lays
  over a motorway until the player has picked a road bridge that spans it. Towns keep to it because a random pick put
  the whole catalogue in one town, the complaint that started this page (user, 2026-10-29).
- Giving a town's bridge another look earns no rating with that town, or repainting one buys rating. Adding tram
  track to it with its look kept still earns some, as in the base game.
- A road bridge keeps its road type when another road button gives it a new look, if that button's vehicles run on it
  (`GetRebuiltBridgeRoadType`), as a road tile keeps its type under new pieces. So the Road button restyles a bridge
  on a town's Street, a type only towns lay and no button offers. A motorway bridge takes a new look from the Motorway
  button alone.
- Tile info shows a bridge's road or track speed, since the bridge adds no limit of its own.
- The motorway guardrail draws on every type.
