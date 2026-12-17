# Profiling

`perf` (`dev-util/perf`) samples the game with its call stacks, and the scripts in `tools/prof/` read its recordings.

## Recording

- Build a frame-pointer game in its own build dir, since `--call-graph fp` needs frame pointers and dwarf stacks fill
  the disk on a long run: `BUILD_DIR=build-prof BUILD_CXX_FLAGS="-fno-omit-frame-pointer
  -mno-omit-leaf-frame-pointer" tools/build.sh [jgrpp dir]`. Freeze it with `freeze.sh <dir> <build dir>/openttd`.
- `PEEPS_BINARY=tools/prof/record.sh PROF_BINARY=<frozen game> PROF_OUT=<name>.perf.data tools/play_test.sh <dir> 4 76`
  records a test run. `PROF_HZ` sets the sample rate, 999 by default.
- `record.sh` passes `-N` (`--no-buildid-cache`), and a `perf record` run by hand needs it too. Without it perf keeps a
  copy of each profiled binary in `~/.debug`, about 580 MB per build, and never clears them. With it, reading a
  recording needs the binary still at its recorded path.
- Throttle the AIs with `PLAY_START="setting script.script_max_opcode_till_suspend 500"`, since the user plays without
  them and their scripts are no target. `stop_ai` deletes the company, which changes the map. Pass the same setting to
  both sides of a `same_test.sh`.
- The run is deterministic, so two builds compare by sample counts, which other sessions' builds don't move the way
  they move wall time.
- Font glyph loading at start (`LoadStringWidthTable`) shows up in a short run and is no loop cost.

## Reading

- `perf script -i <name>.perf.data -F comm,ip,sym > <name>.stacks` writes the stacks as text, and
  `python3 tools/prof/stacks.py <name>.stacks` sums them by function, inclusive and own share. `--under NAME` keeps only
  the frames below a function, `--callers NAME` lists its direct callers, `--min` and `--top` cut the list.
- `tools/prof/lines.sh <name>.perf.data <binary> <function> [top]` puts a function's own samples on source lines with
  their inline chain, in a few seconds.
