#!/usr/bin/env bash
# same_test.sh <run dir> <binary A> <binary B> [months] [day length] [save]: plays one save with two builds side by side
# and requires their month logs to match line for line, wall time and memory aside. Proves a pure refactor changed no
# behaviour. Given the same binary twice, it checks the game itself repeats. PLAY_LOG, PLAY_START and PLAY_STEPS reach
# both runs.
set -euo pipefail
source "$(dirname "$0")/testlib.sh"

D=$(realpath -m "$1")
A=$(realpath "$2")
B=$(realpath "$3")
MONTHS=${4:-6}
DAY_LENGTH=${5:-28}
SAVE=$(realpath -e "${6:-$DEFAULT_SAVE}")

case "$A/" in "$D"/*) echo "binary A is inside the run dir $D, which this test empties" >&2; exit 1 ;; esac
case "$B/" in "$D"/*) echo "binary B is inside the run dir $D, which this test empties" >&2; exit 1 ;; esac
fresh_dir "$D"
binary_a=$(freeze_binary "$D/frozen_a" "$A")
binary_b=$(freeze_binary "$D/frozen_b" "$B")

PEEPS_BINARY=$binary_a "$TOOLS/play_test.sh" "$D/a" "$MONTHS" "$DAY_LENGTH" "$SAVE" > "$D/a.out" 2>&1 &
run_a=$!
PEEPS_BINARY=$binary_b "$TOOLS/play_test.sh" "$D/b" "$MONTHS" "$DAY_LENGTH" "$SAVE" > "$D/b.out" 2>&1 &
run_b=$!
kill_on_exit $run_a $run_b
status=0
wait $run_a || status=1
wait $run_b || status=1
KILL_ON_EXIT=
rm -rf "$D/frozen_a" "$D/frozen_b"
cat "$D/a.out" "$D/b.out"
# Each run copies the sets and PeepsAI itself, so an edit between the copies would pass for a change in behaviour.
if ! diff -r -q "$D/a/newgrf" "$D/b/newgrf" > /dev/null || ! diff -r -q "$D/a/ai" "$D/b/ai" > /dev/null; then
	echo "FAIL same: the two runs loaded different builds of the sets or PeepsAI" >&2
	status=1
fi
python3 -I "$TOOLS/test_logs.py" compare same "$D/a" "$D/b" "$MONTHS" || status=1
exit $status
