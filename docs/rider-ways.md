# Route planner: which ways riders may take

The peeps' change to the link graph's flow solver (`src/linkgraph/mcf.cpp`). The rule and why:
[design/rider-detours.md](design/rider-detours.md). Read before changing the solver, a job's copied data or how often a
line runs.

- `LinkGraphJob::GatherHeadways` copies the minutes between two runs over each edge at spawn, on the main thread, from
  `FindLineHopHeadways` (`src/peeps/peep_line.cpp`). The job thread never reads a line. The copy is saved with the job
  (`headways`), or a client that joins mid job plans other ways.
- It holds one entry an edge in the graph's order, edges from a node to itself left out, as `LinkGraphJob::Init` walks
  them. `PeepDemandFitsGraph` refuses a loaded job whose count differs. Without peep demand it is empty, and the solver
  runs as the base game's (`LimitsDetours`).
- `LimitWays` sets `DemandAnnotation::longest_way` once a job: `LongestWay` takes the quickest way, full or not, from
  `QuickestWays`. Edge lengths and limits are both in peep time, ticks.
- The first pass skips a way past the limit. Riders with nothing assigned yet go on the quickest way over its
  saturation, as the base game does once for any way. The second pass puts the rest on the ways with flow, or on the
  quickest way when the one it picked is past the limit.
- Both passes keep two kinds of path alive at once in one arena, so it hands out items of `PATH_ITEM_BYTES`, the larger
  of the two.
