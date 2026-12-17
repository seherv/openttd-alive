# World generation

- `src/worldgen/`: `land_pass.cpp` drives ranges, coast, field, rivers and islands, `towns.cpp` places towns by the
  land, `town_skeleton.cpp` lays main roads before growth (called from `town_cmd.cpp` after founding). Read the Built
  lines in docs/design/world-generation-for-reach.md before changing them.
- Times on a 1024 map with our sets, seeds 1, 7 and 11 (2026-12-03): the land pass 0.7 to 0.8 s, the town skeleton
  pass 0.9 to 1.3 s, a whole generation about 7 s against stock's 1 s, in step with the map's area. The Built lines
  on the design page give each step's time when it was built, so they read lower. Time a change with
  `tools/worldgen/maps.sh`, whose `run<seed>.log` holds a `Land pass:` and a `Town skeletons:` line with the ms.
