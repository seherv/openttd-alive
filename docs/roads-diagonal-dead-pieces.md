# Diagonal roads, dead pieces

How the game takes up a piece that leads nowhere on a junction tile, decided in
[design/diagonal-junctions.md](design/diagonal-junctions.md) Dead pieces. Read before changing a path that lays or
removes a piece on a junction tile, a site that flushes the check queue, or a town's stub.

## The rule

- `DeadRoadHalfPieces(tile)` in `road_cmd.cpp`: the pieces of a junction tile (V or mixed, not motorway) whose end
  away from the joint is open (`HalfPieceEndOpen`).
- `RoadHalfPiecesToTakeUp(tile)` is the same set, empty while a vehicle stands on the tile, road works run there or
  the test switch keeps dead pieces.
- A piece goes through `RemoveRoadHalfPieces`, which keeps the tile's other road and its ways
  (`LeaveRoadHalfPieces`). Its cost is dropped, so taking up is free.

## When it runs

- `HalfPieceNeighboursChanged` queues the changed tile and its four neighbours in `_dead_half_piece_checks`.
  `TakeUpDeadRoadHalfPieces()` empties the queue, sorted by tile, and runs again while a removal queued more.
- It runs after a top level command's exec (`DoCommandPInternal`), each tick after `OnTick_Lines()`, in the editor's
  tick, at the end of world generation, and in the test commands that change roads. It runs late because one command
  can leave a piece dead midway: a depot built over a stub clears the stub's tile first.
- `TileLoop_Road` queues a tile that still holds a dead piece, so one that waited under a vehicle or road works goes
  within a tile loop.
- The queue is not saved. It is empty between ticks, and `InitializeGame` and the end of `AfterLoadGame` clear it, so
  a joining client starts with none.

## Builds

- `CmdBuildDiagonalRoad` takes back each piece its own run left dead before it returns, refunds the road bits that
  freed and counts the piece as not built. A click that built nothing else fails with
  `STR_ERROR_ROAD_DIAGONAL_DEAD_END`. The command is `CMD_NO_TEST`, so a plain test run prices the piece and the
  exec refuses.
- A town's build (`_current_company == OWNER_TOWN`) skips the take-back. Growth and the town skeleton lay a stub and
  then its street, one tile a command, within one tick or one generation pass, so the queue judges the stub once the
  street is in or refused.
- A trial (`RoadBuildTrial`) takes the piece back on its own saved tiles (`TakeUpRoadHalfPiecesInTrial`), and the
  ghost settles the whole trial with `RoadBuildTrial::TakeUpDeadPieces()` before it captures the scene, so it shows
  what the map will hold.
- The refund is priced at the tile's own road type, as the piece was charged. A piece laid on a stub's end also ran
  the stub across the tile. That half stays and is paid for, so the build still counts.

## Tests

- `tools/roadset/diagonal_show/dead_pieces.sh <dir> <binary>`: headless, one section a case in `dead_pieces.scr`,
  the wanted lines in `dead_pieces_expect.txt`. Cases: a click on a road, a run crossing a road with each side then
  removed, a branch off a run, a straight over a run's end, a depot over a stub, a lone click on grass, a drag that
  stops short at a depot and pays 9 road bits, a drag that reaches the road, a drag off a road's last tile whose
  next piece is refused (two-way, one-way, and off a half tile), which must leave that tile as it stood, one that
  bends into another road's end, one beside a parallel run off a one-way road, one whose next tile holds tram track,
  one off a one-way tile after a pair, and a kept piece the tile loop takes.
- `peeps_diagroad nubs keep` keeps dead pieces, and `nubs take` takes them up again as in play and flushes at once.
  Single player only, not saved. `stubs.sh`, `bend_shots.sh`, `junctions.sh` and `oneway.sh` keep them: the first two
  shoot the open stub's art, the last two lay their junctions a piece at a time and test lone pieces on a straight.
  `tools/roadset/join_check.sh` keeps them for its junction tip layout.
