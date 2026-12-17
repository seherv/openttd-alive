#!/usr/bin/env bash
# Usage: diagonal_shot.sh <scene dir> <binary> <out prefix> [seconds...]. Shoots walkers on diagonal pieces at 2x zoom
# on its own Xvfb (SHOT_DISPLAY, default :84): loads the diagonal.sh end save in the GUI, where a paved run with a
# straight crossing it lies beside the town centre, runs it and grabs <out prefix>_N.png after each wait.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"
S=$(realpath "${1:?scene dir}")
binary=$(realpath "${2:?binary}")
out=${3:?out prefix}
shift 3
D="$S/shot"
fresh_dir "$D"
mkdir -p "$D/scripts"
cp -r "$S/ai" "$D/"
copy_grfs "$D"
SHOT_DISPLAY=${SHOT_DISPLAY:-:84}
# Another session's server on the display would take this game's keys and shots, so a taken one stops the run.
if [ -e "/tmp/.X11-unix/X${SHOT_DISPLAY#:}" ]; then echo "display $SHOT_DISPLAY is taken, pick another SHOT_DISPLAY" >&2; exit 1; fi
Xvfb "$SHOT_DISPLAY" -screen 0 1920x1200x24 -nolisten tcp > "$D/xvfb.log" 2>&1 &
xvfb=$!
kill_on_exit $xvfb
for _ in $(seq 50); do [ -e "/tmp/.X11-unix/X${SHOT_DISPLAY#:}" ] && break; sleep 0.1; done
kill -0 $xvfb 2>/dev/null || { echo "Xvfb did not start on $SHOT_DISPLAY, see $D/xvfb.log" >&2; exit 1; }
: > "$D/x.cfg"
# The running game holds the main view where the save left it, so each shot pauses before it moves the view.
printf 'pause\nsetting locale.currency EUR\nscript ready.txt\ngetdate\nscript\n' > "$D/scripts/game_start.scr"
(cd "$D" && DISPLAY=$SHOT_DISPLAY exec "$binary" -c "$D/x.cfg" -g "$S/save/diagonal.sav" -v sdl -s null -m null -r 1920x1200 > "$D/gui.log" 2>&1) &
game=$!
kill_hard_on_exit $game
# The console key reaches the game only once the save is up, and a lost first key leaves the console toggle out of step.
for _ in $(seq 600); do [ -s "$D/ready.txt" ] && break; kill -0 $game 2>/dev/null || { echo "game exited, see $D/gui.log" >&2; exit 1; }; sleep 0.1; done
[ -s "$D/ready.txt" ] || { echo "game not up after 60 s, see $D/gui.log" >&2; exit 1; }
sleep 1
console() {
	DISPLAY=$SHOT_DISPLAY xdotool key grave
	sleep 0.3
	DISPLAY=$SHOT_DISPLAY xdotool type --delay 5 "$1"
	DISPLAY=$SHOT_DISPLAY xdotool key Return
	sleep 0.3
	DISPLAY=$SHOT_DISPLAY xdotool key grave
	sleep 0.5
}
console "unpause"
DISPLAY=$SHOT_DISPLAY xdotool mousemove 1919 1199
n=0
for wait_seconds in "${@:-20}"; do
	sleep "$wait_seconds"
	n=$((n + 1))
	console "pause"
	console "zoomto ${SHOT_ZOOM:-1}"
	console "scrollto instant ${SHOT_X:-246} ${SHOT_Y:-212}"
	sleep 1.5
	DISPLAY=$SHOT_DISPLAY import -window root "${out}_$n.png"
	echo "shot ${out}_$n.png"
	console "unpause"
done
