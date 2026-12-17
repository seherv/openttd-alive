#!/usr/bin/env bash
# Usage: park_tiles.sh <work dir> [normal | 2x | 4x]. Plays the building rows of the car park blueprint
# (docs/design/car-parks-blueprint.md, rows 1 to 13 and 46) on the flat scene map headless, with the cases and their
# check in park_tiles.py. Saves save/parks.sav, loads it once more to compare the car parks after a load, and with a
# zoom shoots each wall, bridge and facing case into screenshot/ on its own Xvfb (SHOT_DISPLAY, default :68).
# PEEPS_BINARY picks a frozen game, else it freezes the live build.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
source "$here/../testlib.sh"
W=$(realpath -m "${1:?work dir}")
zoom=${2:-}
fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai"
copy_grfs "$W"
binary=$(game_binary "$W")
cp -r "$here/../roadset/diagonal_show/BendsIdle" "$W/ai/"
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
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
max_town_heightlevel = 2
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

# play <log> <game args>...: runs the game headless until its script quits it.
play() {
	local log=$1
	shift
	(cd "$W" && PEEPS_TEST=1 exec timeout 300 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null "$@" > "$W/$log" 2>&1) &
	local game=$!
	kill_on_exit $game
	wait $game || { echo "the game ended with code $?, see $W/$log" >&2; exit 1; }
}

printf '%s\n' "start_ai BendsIdle" "start_ai BendsIdle" "schedule on-next-calendar-month scripts/m1.scr" > "$W/scripts/game_start.scr"
{
	echo "script build.txt"
	python3 "$here/park_tiles.py" lines
	printf '%s\n' "script" "script before.txt" "peeps_parking tiles" "check_caches" "script" "save parks" "quit"
} > "$W/scripts/m1.scr"
play build.log -g "$W/scene_map.png" -G 5
failed=0
python3 "$here/park_tiles.py" check "$W/build.txt" || failed=1

printf '%s\n' "script after.txt" "peeps_parking tiles" "check_caches" "script" "quit" > "$W/scripts/game_start.scr"
play load.log -g "$W/save/parks.sav"
if cmp -s <(grep parktile "$W/before.txt") <(grep parktile "$W/after.txt"); then
	echo "ok   $(grep -c parktile "$W/after.txt") car park tiles are the same after a load"
else
	echo "FAIL the car parks changed over a save and a load, see $W/before.txt and $W/after.txt"
	failed=1
fi
for log in before after; do
	if grep -v parktile "$W/$log.txt" | grep -i -E "infrastructure|mismatch|inconsisten"; then
		echo "FAIL check_caches, see $W/$log.txt"
		failed=1
	fi
done

if [ -n "$zoom" ]; then
	SHOT_DISPLAY=${SHOT_DISPLAY:-:68}
	if [ -e "/tmp/.X11-unix/X${SHOT_DISPLAY#:}" ]; then echo "display $SHOT_DISPLAY is taken, pick another SHOT_DISPLAY" >&2; exit 1; fi
	Xvfb "$SHOT_DISPLAY" -screen 0 1280x800x24 -nolisten tcp > "$W/xvfb.log" 2>&1 &
	kill_on_exit $!
	for _ in $(seq 50); do [ -e "/tmp/.X11-unix/X${SHOT_DISPLAY#:}" ] && break; sleep 0.1; done
	{ echo pause; echo "peeps_parking fill 1000 1"; python3 "$here/park_tiles.py" shots "$zoom"; } > "$W/scripts/game_start.scr"
	: > "$W/gui.cfg"
	(cd "$W" && DISPLAY=$SHOT_DISPLAY PEEPS_TEST=1 exec "$binary" -x -c "$W/gui.cfg" -g "$W/save/parks.sav" -v sdl -b 32bpp-anim -s null -m null -r 1280x800 > "$W/gui.log" 2>&1) &
	gui=$!
	kill_hard_on_exit $gui
	last=$(python3 "$here/park_tiles.py" shots "$zoom" | tail -1 | awk '{print $NF}')
	for _ in $(seq 1200); do
		[ -f "$W/screenshot/$last.txt" ] && grep -q '^end' "$W/screenshot/$last.txt" && break
		kill -0 $gui 2>/dev/null || { echo "the game ended, see $W/gui.log" >&2; exit 1; }
		sleep 0.1
	done
	echo "$(find "$W/screenshot" -name '*.png' | wc -l) pictures in $W/screenshot"
fi
drop_binary "$W"
exit $failed
