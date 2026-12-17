#!/usr/bin/env bash
# Usage: town_junctions.sh <work dir> <binary> [view]...: lays town_junctions_scene.py's blocks on the flat scene map
# headless and saves save/town_junctions.sav, then loads it paused on SHOT_DISPLAY (default :70) by day and grabs each
# view to <work dir>/shots/<name>.png. A view is name:x:y:zoom, zoom as `zoomto` takes it (2 normal, 1 2x in). With no
# view it shoots each block at normal zoom.
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")
shift 2

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/scene" "$W/shots"
copy_grfs "$W"
python3 "$here/town_junctions_scene.py" "$W/scene"
scene_map "$W/scene_map.png"
cat > "$W/test.cfg" <<CFG
[game_creation]
map_x = 8
map_y = 8
landscape = temperate
starting_year = 2020
amount_of_rivers = 0
heightmap_height = 15
custom_town_number = 1
tree_placer = 0
[difficulty]
number_towns = 4
industry_density = 0
max_no_competitors = 0
infinite_money = true
[economy]
day_length_factor = 1
max_town_heightlevel = 2
place_houses = fully constructed
[vehicle]
road_side = right
[locale]
currency = EUR
[gui]
autosave_interval = 0
[newgrf]
peeps_industries.grf =
peeps_road_vehicles.grf =
peeps_roads.grf =
CFG
{
	echo "peeps_newcompany Scene"
	echo "setting economy.place_houses 2"
	echo "script build.txt"
	cat "$W/scene/build.txt"
	echo "script"
	printf 'save town_junctions\nquit\n'
} > "$W/scripts/game_start.scr"
(cd "$W" && exec timeout 300 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G 5 > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=
[ -f "$W/save/town_junctions.sav" ] || { echo "town_junctions: FAIL no save, see $W/run.log" >&2; exit 1; }
echo "town_junctions: $(grep -c "refused" "$W/build.txt" || true) refused, houses included; roads refused:"
grep "refused" "$W/build.txt" | grep -v "house" | head -20 || true

views=("$@")
if [ ${#views[@]} -eq 0 ]; then
	while read -r name x y; do views+=("$name:$x:$y:2"); done < "$W/scene/views.txt"
fi
SHOT_DISPLAY=${SHOT_DISPLAY:-:70}
if [ -e "/tmp/.X11-unix/X${SHOT_DISPLAY#:}" ]; then echo "display $SHOT_DISPLAY is taken, pick another SHOT_DISPLAY" >&2; exit 1; fi
Xvfb "$SHOT_DISPLAY" -screen 0 1920x1200x24 -nolisten tcp > "$W/xvfb.log" 2>&1 &
xvfb=$!
kill_on_exit $xvfb
for _ in $(seq 50); do [ -e "/tmp/.X11-unix/X${SHOT_DISPLAY#:}" ] && break; sleep 0.1; done
kill -0 $xvfb 2>/dev/null || { echo "Xvfb did not start on $SHOT_DISPLAY, see $W/xvfb.log" >&2; exit 1; }
: > "$W/x.cfg"
printf 'pause\nsetting locale.currency EUR\npeeps_night 720\nscript ready.txt\ngetdate\nscript\n' > "$W/scripts/game_start.scr"
: > "$W/ready.txt"
(cd "$W" && DISPLAY=$SHOT_DISPLAY exec "$binary" -c "$W/x.cfg" -g "$W/save/town_junctions.sav" -v sdl -s null -m null -r 1920x1200 > "$W/gui.log" 2>&1) &
gui=$!
kill_hard_on_exit $gui
# The console key reaches the game only once the save is up, and a lost first key leaves the console toggle out of step.
for _ in $(seq 600); do [ -s "$W/ready.txt" ] && break; kill -0 $gui 2>/dev/null || { echo "game exited, see $W/gui.log" >&2; exit 1; }; sleep 0.1; done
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
for view in "${views[@]}"; do
	IFS=: read -r name x y zoom <<< "$view"
	console "zoomto $zoom"
	console "scrollto instant $x $y"
	DISPLAY=$SHOT_DISPLAY xdotool mousemove 1919 1199
	sleep 1.5
	DISPLAY=$SHOT_DISPLAY import -window root "$W/shots/$name.png"
	echo "shot $name"
done
