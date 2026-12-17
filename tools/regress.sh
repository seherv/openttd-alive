#!/usr/bin/env bash
# regress.sh <work dir> [sync months]: the standing checks before a commit, run side by side on one frozen copy of
# the live build, or of PEEPS_BINARY, such as a worktree's build. A dedicated server and a joining client
# (sync_test.sh), 6 months of single player at day length 76 (play_test.sh), the modular airport scene (planes/run.sh,
# since the standing save has no planes), and the 16-month timing against stock JGR (peep_bench.sh) when jgrpp-stock is
# built. Prints one line per check and fails if any failed. The sync test's 20 months cover one peep day, a fixed tick
# count, and a year end, in about 2 minutes.
set -euo pipefail
source "$(dirname "$0")/testlib.sh"
# The suite is long batch work, so it runs at nice 15 like a full rebuild, below single tests and small builds.
if [ "$(nice)" -lt 15 ]; then renice --priority 15 -p $BASHPID > /dev/null; fi

W=$(realpath -m "$1")
SYNC_MONTHS=${2:-20}

fresh_dir "$W"
export PEEPS_BINARY
PEEPS_BINARY=$(freeze_binary "$W/frozen" "${PEEPS_BINARY:-}")
echo "build $("$PEEPS_BINARY" -h 2>&1 | head -1)"

declare -A pids
"$TOOLS/sync_test.sh" "$W/sync" "$SYNC_MONTHS" > "$W/sync.out" 2>&1 &
pids[sync]=$!
"$TOOLS/play_test.sh" "$W/play" 6 76 > "$W/play.out" 2>&1 &
pids[play]=$!
"$TOOLS/planes/run.sh" "$W/planes" > "$W/planes.out" 2>&1 &
pids[planes]=$!
if [ -x "$STOCK_BINARY" ]; then
	"$TOOLS/peep_bench.sh" "$W/bench" > "$W/bench.out" 2>&1 &
	pids[bench]=$!
else
	echo "skip bench: no stock build at $STOCK_BINARY"
fi
kill_on_exit "${pids[@]}"

failed=0
for name in sync play planes bench; do
	[ -n "${pids[$name]:-}" ] || continue
	if wait "${pids[$name]}"; then
		echo "ok   $name: $(grep -m1 -E '^(sync|play):|^peeps:|^ok planes:' "$W/$name.out" || true)"
	else
		failed=1
		echo "FAIL $name, details in $W/$name.out:"
		# The airport check prints its faults above its FAIL line, the others below theirs.
		grep -B8 -A8 -m1 '^FAIL' "$W/$name.out" | sed 's/^/    /' || tail -5 "$W/$name.out" | sed 's/^/    /'
	fi
done
KILL_ON_EXIT=
if [ -f "$W/bench.out" ]; then
	grep -E '^(peeps|stock):' "$W/bench.out" | sed 's/^/     bench /' || true
fi
rm -rf "$W/frozen"
exit $failed
