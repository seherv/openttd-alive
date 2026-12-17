# Development speed

development speed (2026-10-08). Sessions from 10-01 to 10-07 held 41.5 busy agent hours: 39% model reasoning, 15% game
test runs and polling, 11% idle waiting on the review agent, 7.5% builds. Agreed: run the review alongside the long
tests (saved as a project memory), a standing sync and regression script in tools/ (building), test console commands in
their own file, hidden and refused unless the game starts with PEEPS_TEST=1, instead of patches, and lld through this
machine's CMake cache. Refactor of our code agreed (2026-10-08), JGR's own code untouched: pure moves only, each proven
by identical same-seed runs and a sync test. Our code moves out of JGR's files into src/peeps/ by subsystem, peep.cpp
splits along the same lines, peep.h splits into hooks and internals, the test commands move in-tree behind PEEPS_TEST=1,
and each must-stay-in-sync rule in AGENTS.md gets one owner in code or stays a rule. The harness and lld are done. A
Fable agent started from session openttd-alive-aa runs the refactor. Night queue (user, 2026-10-08): after the refactor,
openttd-alive-aa builds slice 2 and then the other build: lines, one fresh agent per step, one step after another. A
step that needs the user's choice stops with a discuss: line and the queue moves on.
