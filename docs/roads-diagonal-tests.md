# Diagonal road tests

Test commands and scene scripts for diagonal road pieces, split from [roads-diagonal.md](roads-diagonal.md). Read before
running or changing one of them.

- `peeps_diagroad` lays, removes and inspects pieces and terraforms corners from the console (its `CC_HELP`).
- `tools/roadset/diagonal_show/run.sh <dir> <binary>` drives buses through each run and the pair and tries every
  refusal ([tools.md](tools.md) Road tests). It fails on a vehicle part outside its piece's half tile
  (`peeps_roadruns buses`), on the pair driven against its way, on no overtake on the pair or a semi's parts bunched
  by a lane change, on a reversal on a carriageway other than the U-turn across the median, or when run T is not
  faster than the staircase. Buses must cross each of the scene's 9 spread ends both ways (`spread <run> <end> in` and
  `out`), and no part on a bent half may leave its drawn band (`roadruns bends`). Run V meets a run at a right angle.
  In February the scene AI bulldozes a piece of the
  pair's upper carriageway, laid again after March, so its buses must turn across the median at the open end (`pair
  turned`) and none may turn there once it is laid again (`late median turns`). Block L is a lone piece and block M a
  lone pair in a ring, each with buses. In February a piece laid beside L makes it a run's end, and a stub onto its
  straight turns that end diagonal. March undoes both, and `ends` lines log every kind on the way.
- `tools/roadset/diagonal_show/oneway.sh <dir> <binary>` lays a town's one-way ring of lone pieces with a T on one
  side, a side road on the others and a dead end across a junction's joint, with buses between each pair of arms. It
  fails on a bus part against the way (`roadruns oneway`, U-turns on junction tiles included), a tile's way other than
  laid, a refusal that differs (a company toggling the town's ring, a company's one-way drag over its own junction
  tile), or a jump on pieces. `oneway_dirs.py` checks the sampled trackdirs against the laid ways and the T's branch
  both ways, without the game's track status. Its case rows hold two one-way runs crossing, a pair beside a one-way
  piece it meets and one it does not, `DRD_BOTH` on a corner and one-tile clicks each way. It saves `save/oneway.sav`
  for `bend_shots.sh` with `SHOT_SAVE=oneway`.
- `tools/roadset/diagonal_show/dead_pieces.sh <dir> <binary>` checks that the game takes up dead pieces, and
  `peeps_diagroad nubs keep` holds them for the scenes that need them
  ([roads-diagonal-dead-pieces.md](roads-diagonal-dead-pieces.md) Tests).
- `tools/roadset/diagonal_show/motorway.sh` checks diagonal motorways
  ([roads-diagonal-motorway.md](roads-diagonal-motorway.md) Test).
- `tools/roadset/diagonal_show/caps.sh <dir> <binary>` drives a bus and a semi through a pair cut one tile past its
  last pair tile, with a one-way loop round two stops, so each reaches its second stop only by the cap U-turn
  (`RoadHalfPiecePairTurnsAt`). Blocks repeat it with a side road off the straight the way in spreads into, a V into
  the way in, both carriageways cut, and the way out starting at the cap tile into a straight or a V. The cut, both,
  straight and V-partner blocks run again turned a quarter for a left and right pair, and the two sets together drive
  every `PairCapIndex` kind a vehicle on the right turns under. Others
  put a depot's back, a depot's side, a rail line or a drive-through stop across the end on the cut tile, or a level
  crossing on each axis, a corner raised, a canal, the map edge, a house or a bridge head ramping away, and drive under
  the cap. The crossing that meets the way in draws no cap, and its vehicles leave by a side road, so YAPF never sends
  them into the capless end. Blocks with no vehicles check that a one-way road coming in, a bridge head or bay facing
  the pair and a tunnel portal facing it draw no cap. A bay facing away is refused, since a yard's head may not meet a
  road, and a portal facing away would lift the pair's corners. It fails on a refused build, a cap tile with
  another cap or turning edges than its block's, any pair tile turning at an edge its cap does not cover, a vehicle
  making under 6 trips or standing 150 ticks, a jump, a part off its half or off the drawn asphalt. `ROAD_SIDE=left`
  runs it on the left, where its ways no longer fit.
- `run.sh`, `junctions.sh` and `oneway.sh` also fail when a vehicle part on a piece tile stands off the asphalt its
  sprites draw (`roadruns asphalt`), or when none is sampled. `half_piece_tables.py` writes
  `src/table/road_piece_bands.h` from `road_scene.py`'s `point_asphalt`, per strip, lone piece and straight half,
  and `IsOnRoadHalfPieceAsphalt` reads it, the joined cap's asphalt included (`_road_pair_cap_bands`).
- `tools/roadset/diagonal_show/vans.sh <dir> <binary>` sends company vans to stops on a lone run, a run ending open,
  a pair, a one-way run and a T, and a town round to a home beside a run. `vans_check.py` fails on a pick-up off the
  piece beside home, a halt off its drive path's middle, a turn on the pair or the one-way run, a van that never ends,
  a late round, or a round driver from another home than the scene's, since town growth changes move the town's houses.
  It saves `save/vans.sav`.
- A sync test of the scene save needs the frozen build to carry the scene AI: copy `DiagonalShow` into the frozen
  `bin/ai/`, since a save whose AI does not load as saved fails the run.
