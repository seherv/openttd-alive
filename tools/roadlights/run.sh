#!/usr/bin/env bash
# Usage: run.sh <work dir> [months]. Plays the flat 256x256 scene map (testlib.sh scene_map) from 2000 at day length 1
# with Road Hog and the LightTest AI headless. The AI builds one junction per scenario with buses (and trams) on
# crossing and turning routes (LightTest/main.nut), among them a stop two tiles past a junction, a full bay stop beside
# one, a hillside junction, a zebra up a slope and a zebra 2 tiles past a junction with buses tailing close through
# both. Test presses come every few hundred ticks at seven of them, and the town's junctions and zebras take real
# presses from their walkers. The oneway junction's E arm only lets vehicles out, so its post carries the walk head
# alone, and its S arm is a stub beside the end of a tram line, where a tram turns round and comes back.
# The first month script lights every junction through peeps_lights. The toggle junction's lights go off and on each
# month after, and each month logs peeps_lights and check_caches. check.py judges the result. The end save,
# save/lighttest.sav, serves the sync test and the screenshots.
# PEEPS_BINARY picks a frozen game, else it freezes the live build. LIGHTS=0 leaves every junction unlit, for a baseline.
# ROAD_SIDE=left drives on the left.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
months=${2:-6}

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf"
# The roads set paints town junction crosswalks, which the lights must draw over.
cp "$here/../../roadset/build/peeps_roads.grf" "$W/newgrf/"
binary=$(game_binary "$W")
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/LightTest" "$W/ai/"
scene_map "$W/scene_map.png"
cat > "$W/test.cfg" <<CFG
[game_creation]
map_x = 8
map_y = 8
landscape = temperate
starting_year = 2000
amount_of_rivers = 0
heightmap_height = 15
custom_town_number = 1
[difficulty]
number_towns = 4
industry_density = 0
max_no_competitors = 0
competitor_speed = 4
infinite_money = true
[construction]
terraform_per_64k_frames = 1073741824
terraform_frame_burst = 32768
clear_per_64k_frames = 1073741824
clear_frame_burst = 32768
[economy]
max_town_heightlevel = 2
day_length_factor = 1
[vehicle]
road_side = ${ROAD_SIDE:-right}
never_expire_vehicles = true
max_roadveh = 5000
[gui]
autosave_interval = 0
[newgrf]
9787eafe-road_hog_buses_trucks_trams-1.4.1.tar/road_hog-1.4.1/road-hog.grf =
peeps_roads.grf =
CFG
# Roads are under test: `peeps_drivers waive` lets vehicles leave without drivers, as a depot can have no home in reach.
{
	echo "peeps_drivers waive"
	echo "start_ai LightTest"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"

# Junction centres, in LightTest's ScenarioNames order: 4 to a row, 50 tiles apart from 30,30. Toggle is the 7th.
# 186,76 is bitremove's spare straight road, which the AI cuts to a dead end so the light drops.
steps=""
if [ "${LIGHTS:-1}" != 0 ]; then
	steps+="1 script lights.txt"$'\n'
	for k in $(seq 0 15); do
		steps+="1 peeps_lights 1 $((30 + (k % 4) * 50)) $((30 + (k / 4) * 50))"$'\n'
	done
	steps+="1 peeps_lights 1 186 76"$'\n'
	# tailzebra's zebra, 2 tiles out on its east arm.
	steps+="1 peeps_lights 1 132 180"$'\n'
	# Walkers press these every so many ticks, from the scenario table's index: cross, crossing, stream, stop2,
	# bayfull, hill and zebraslope. The town's own junctions and zebras get real presses from their peeps.
	for press in "0 300" "2 200" "5 250" "9 350" "11 400" "12 300" "13 220"; do
		read -r k every <<< "$press"
		steps+="1 peeps_lights presser $((30 + (k % 4) * 50)) $((30 + (k / 4) * 50)) $every"$'\n'
	done
	steps+="1 peeps_lights town top 4 zebras"$'\n'
	steps+="1 peeps_lights reset"$'\n'
	steps+="1 script"$'\n'
	for m in $(seq 2 "$months"); do
		if [ $((m % 2)) = 0 ]; then
			steps+="$m peeps_lights 1 130 80 remove"$'\n'
		else
			steps+="$m peeps_lights 1 130 80"$'\n'
		fi
	done
fi
month_scripts "$W/scripts" "$months" $'getdate\npeeps_lights list\ncheck_caches' $'save lighttest\nquit' "$steps"

(cd "$W" && exec timeout 1800 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-7}" -d script=5 -d command=2 > run.log 2>&1) &
game=$!
kill_on_exit $game
status=0
wait $game || status=$?
KILL_ON_EXIT=
drop_binary "$W"
echo "roadlights: game exit $status"
