#!/usr/bin/env bash
# record.sh: stands in for the game in a test (PEEPS_BINARY=tools/prof/record.sh) and records it with perf.
# PROF_BINARY is a frozen frame-pointer game (docs/profiling.md) and PROF_OUT the recording to write.
# -h goes straight through, since tests print the version first.
set -euo pipefail
if [ "${1:-}" = -h ]; then exec "$PROF_BINARY" "$@"; fi
# Without -N perf copies the ~580 MB binary into ~/.debug on every run, and the copies are never cleared.
exec perf record -N -F "${PROF_HZ:-999}" --call-graph fp -o "$PROF_OUT" -- "$PROF_BINARY" "$@"
