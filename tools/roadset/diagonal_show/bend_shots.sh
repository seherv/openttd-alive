#!/usr/bin/env bash
# Usage: bend_shots.sh <bends work dir> <binary> <out dir> [view]...: loads bends.sh's save, or save/$SHOT_SAVE.sav
# such as oneway.sh's, paused with the GUI on its own Xvfb (SHOT_DISPLAY, default :93) and grabs each view to
# <out dir>/<view>.png. A view is name:x:y:zoom[:night|:day], zoom as `zoomto` takes it (0 is 4x in, 2 normal). The console
# moves between views, and the mouse waits in a corner.
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
W=$(realpath "${1:?bends work dir}")
binary=$(realpath "${2:?binary}")
out=$(realpath -m "${3:?out dir}")
shift 3
mkdir -p "$out"
SHOT_DISPLAY=${SHOT_DISPLAY:-:93}
# Another session's server on the display would take this game's keys and shots, so a taken one stops the run.
if [ -e "/tmp/.X11-unix/X${SHOT_DISPLAY#:}" ]; then echo "display $SHOT_DISPLAY is taken, pick another SHOT_DISPLAY" >&2; exit 1; fi
Xvfb "$SHOT_DISPLAY" -screen 0 1920x1200x24 -nolisten tcp > "$W/xvfb.log" 2>&1 &
xvfb=$!
kill_on_exit $xvfb
for _ in $(seq 50); do [ -e "/tmp/.X11-unix/X${SHOT_DISPLAY#:}" ] && break; sleep 0.1; done
kill -0 $xvfb 2>/dev/null || { echo "Xvfb did not start on $SHOT_DISPLAY, see $W/xvfb.log" >&2; exit 1; }
[ -f "$W/x.cfg" ] || : > "$W/x.cfg"
# stubs.sh's save holds dead pieces the tile loop would take up in the ticks before the pause.
printf 'peeps_diagroad nubs keep\npause\nsetting locale.currency EUR\nscript ready.txt\ngetdate\nscript\n' > "$W/scripts/game_start.scr"
: > "$W/ready.txt"
(cd "$W" && DISPLAY=$SHOT_DISPLAY exec "$binary" -c "$W/x.cfg" -g "$W/save/${SHOT_SAVE:-bends}.sav" -v sdl -s null -m null -r 1920x1200 > "$W/gui.log" 2>&1) &
game=$!
kill_hard_on_exit $game
# The console key reaches the game only once the save is up, and a lost first key leaves the console toggle out of step.
for _ in $(seq 600); do [ -s "$W/ready.txt" ] && break; kill -0 $game 2>/dev/null || { echo "game exited, see $W/gui.log" >&2; exit 1; }; sleep 0.1; done
[ -s "$W/ready.txt" ] || { echo "game not up after 60 s, see $W/gui.log" >&2; exit 1; }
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
clock=clock
for view in "$@"; do
	IFS=: read -r name x y zoom when <<< "$view"
	case "${when:-}" in night) want=0 ;; day) want=720 ;; *) want=clock ;; esac
	if [ "$want" != "$clock" ]; then console "peeps_night $want"; clock=$want; fi
	console "zoomto $zoom"
	console "scrollto instant $x $y"
	DISPLAY=$SHOT_DISPLAY xdotool mousemove 1919 1199
	sleep 1.5
	DISPLAY=$SHOT_DISPLAY import -window root "$out/$name.png"
	echo "shot $name"
done
