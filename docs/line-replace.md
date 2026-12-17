# Line fleet replacement

Replace fleet on a line, the model a retired one goes to, and the depot a train picks to swap in. The game side is
`peep_line.cpp` and `train_cmd.cpp`, the rest of lines in [lines-code.md](lines-code.md), the roster decision in
[design/train-roster-and-track.md](design/train-roster-and-track.md).

- Replace fleet: `ReplaceLineFleet` sets autoreplace on the line's group for each model in the members' chains,
  wagons included, to the newest one that can carry every cargo that model carries there, so vehicles swap at their
  next depot visit and stay on the line (`OnLineVehicleReplaced`). A model no longer sold goes to the sold one nearest
  its top speed that fits the line (`ReplacementModel`, `LineMisfitOf`): an aircraft's range covers the longest leg,
  and an articulated road vehicle's has a drive-through stop of its road type at every stop. A model still sold with
  no newer one that fits stays. A retired one with no fit fails the command, naming the fix (`ReplacementMisfit`):
  power on the track of the line's stops whose platforms share one rail type and under its running trains, the range
  or the stops, else no newer model when no sold model carries its cargo. A unit on a depot tile, entering or leaving
  too, counts only when the stops and running trains give no track, since a diesel on a wired line can use a plain
  depot. With no model to swap at all, it names the fix for the first still-sold model a misfit holds back, else says
  there is no newer model. A train fails it too without a depot it reaches that can build all its replacements
  (`TrainReachesDepot`, searched from its reservation when its lookahead is stale), checked per train.
- A train with a replacement due searches first for a depot that can build it (`FindClosestTrainDepot`,
  `DepotRailTypesBuilding`), any train, not only a line's, since autoreplace fails in a depot without power for it.
  It takes one within the service limit when servicing (doubled while it already heads for one, as for the nearest),
  within the go-to-depot penalty past the nearest depot when sent, and at any distance on a line's own depot trip
  (`_line_depot_trip`), while a player's send keeps the penalty limit. That pick marks the
  order `Specific` (`ClosestDepot::specific`), so neither the path finder's any-depot search nor the junction retarget
  trades it for a nearer depot, and the train drives on through any other depot it turns in. A depot it only turns
  in skips its autoreplace, so it posts no failed renewal (`VehicleEnterDepot`).
- An old save's plain track stays as it is, since plain track can't be built in new games. A line's electric
  replacement gets lost short of a plain stretch, the line map draws that leg broken (`IsLineLegBroken`), and the
  player wires it (`peeps_line convert` in tests).
- Tests: `peeps_line passdepot` and `passcheck` check a train driving through a plain depot to its wired one
  ([test-command-gotchas.md](test-command-gotchas.md)).
