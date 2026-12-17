#!/usr/bin/env bash
# ui_shot.sh <work dir> <save> <out prefix> <seconds>...: load <save> with the GUI on Xvfb :77 (SHOT_DISPLAY picks
# another), run the console commands in UI_SHOT_START (one per line), and grab the screen to <out prefix>_N.png after
# each wait in turn. UI_SHOT_CROP=WxH+X+Y keeps only that part of the screen, so a check reads the window under change.
set -e
# For PEEPS_TEST, which shows the peeps_townwin and peeps_news test commands, and copy_grfs.
source "$(dirname "$0")/testlib.sh"
D=$(realpath "$1"); SAVE=$(realpath "$2"); OUT=$3; shift 3
B=${UI_SHOT_BINARY:-$(realpath "$(dirname "$0")/../jgrpp/build/openttd")}
mkdir -p "$D/scripts"
copy_grfs "$D"
[ -f "$D/x.cfg" ] || : > "$D/x.cfg"
# Test saves from before the euro default keep pounds, while the game is set in continental Europe.
printf '%s\n' "setting locale.currency EUR" "${UI_SHOT_START:-}" > "$D/scripts/game_start.scr"
# exec, so $! is the game and not a subshell that would leave it running.
SHOT_DISPLAY=${SHOT_DISPLAY:-:77}
(cd "$D" && DISPLAY=$SHOT_DISPLAY exec "$B" -c "$D/x.cfg" -g "$SAVE" -v sdl -s null -m null -r 1920x1200 > "$D/gui.log" 2>&1) &
pid=$!
# The SDL driver answers SIGTERM with the quit prompt, so a failed shot or a Ctrl-C ends it with SIGKILL.
kill_hard_on_exit $pid
crop=()
if [ -n "${UI_SHOT_CROP:-}" ]; then crop=(-crop "$UI_SHOT_CROP" +repage); fi
n=0
for wait_seconds in "$@"; do
	sleep "$wait_seconds"
	n=$((n + 1))
	# The game draws its own cursor where Xvfb puts the pointer, mid-screen, so park it in the corner first.
	DISPLAY=$SHOT_DISPLAY xdotool mousemove 1919 1199 && sleep 0.3 || echo "ui_shot: xdotool failed, the cursor shows" >&2
	DISPLAY=$SHOT_DISPLAY import -window root "${crop[@]}" "${OUT}_$n.png"
done
