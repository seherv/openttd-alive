#!/usr/bin/env bash
# play_test.sh <run dir> [months] [day length] [save]: plays the standard save, or <save>, headless and unthrottled.
# Each month logs the log_lines set (testlib.sh) and the console lines in PLAY_LOG to m<N>.txt. PLAY_START lines run at the start and PLAY_STEPS lines ("<month> <console line>") at the top of their month.
# Saves save/end.sav at the end, then loads it for 10 ticks and logs getdate and both checks to reload.txt. Fails on a
# missing month, a broken check, a crash or an end save that does not load. PEEPS_BINARY picks a frozen game, else it freezes the live
# build.
set -euo pipefail
source "$(dirname "$0")/testlib.sh"

D=$(realpath -m "$1")
MONTHS=${2:-6}
DAY_LENGTH=${3:-76}
SAVE=$(realpath -e "${4:-$DEFAULT_SAVE}")

fresh_dir "$D"
mkdir -p "$D/scripts" "$D/save"
copy_grfs "$D"
binary=$(game_binary "$D")
cp "$TESTBASE/x.cfg" "$D/x.cfg"
{
	echo "setting economy.day_length_factor $DAY_LENGTH"
	[ -n "${PLAY_START:-}" ] && printf '%s\n' "$PLAY_START"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$D/scripts/game_start.scr"
month_scripts "$D/scripts" "$MONTHS" "$(log_lines "${PLAY_LOG:-}")" $'save end\nquit' "${PLAY_STEPS:-}"

start=$(date +%s)
# In the background, since bash runs no trap while a foreground child runs.
(cd "$D" && exec timeout "${PLAY_TIMEOUT:-5400}" "$binary" -x -c "$D/x.cfg" -g "$SAVE" -v null:until_exit -s null -m null > "$D/run.log" 2>&1) &
game=$!
kill_on_exit $game
while kill -0 $game 2>/dev/null; do
	if grf_missing "$D/run.log"; then
		echo "play: the save needs a NewGRF that is missing or too new to load, see $D/run.log" >&2
		kill $game
		break
	fi
	if ai_fallback "$D/run.log"; then
		echo "play: the save's AI did not load as saved, see $D/run.log" >&2
		kill $game
		break
	fi
	sleep 1
done
status=0
wait $game || status=$?
KILL_ON_EXIT=
echo "play: $(( $(date +%s) - start )) s, game exit $status"
reload=()
if [ "$status" -eq 0 ]; then
	# A save written mid-game holds what the standing save lacks, such as large link graph wants, so load it once.
	printf 'script reload.txt\ngetdate\npeeps_check\npeeps_farm check\nscript\n' > "$D/scripts/game_start.scr"
	(cd "$D" && exec timeout 600 "$binary" -x -c "$D/x.cfg" -g "$D/save/end.sav" -v null:ticks=10 -s null -m null > "$D/reload.log" 2>&1) &
	game=$!
	kill_on_exit $game
	reload_status=0
	wait $game || reload_status=$?
	KILL_ON_EXIT=
	echo "reload: game exit $reload_status"
	reload=(--reload-exit "$reload_status")
fi
drop_binary "$D"
python3 -I "$TOOLS/test_logs.py" check "$D" "$MONTHS" --exit "$status" "${reload[@]}"
