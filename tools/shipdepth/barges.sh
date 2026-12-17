#!/usr/bin/env bash
# Usage: barges.sh <work dir> [months]. Plays the river barges on the ship depth scene's map (depth_map.py): the sea at
# 20 m and the inlet, a river up into the land, at 3.5 m like an upper river. ShipDepth with scene=1 tries each barge's
# refits in its depot, then runs all four full from a quay on the sea's south coast to a dock up the inlet.
# barges_check.py reads the run: the Europa barge sails loaded, the others leave capped part full by the inlet's depth.
# The end save, save/barges.sav, has the barges on the inlet for a screenshot.
# PEEPS_BINARY picks a frozen game, else it freezes the live build.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
months=${2:-3}

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf"
# The industry set brings the cargos the barges refit to.
cp "$ROOT/industryset/build/peeps_industries.grf" "$ROOT/shipset/build/peeps_ships.grf" "$W/newgrf/"
binary=$(game_binary "$W")
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/ShipDepth" "$W/ai/"
PYTHONPATH="$TOOLS:$TOOLS/shippace" python3 "$here/depth_map.py" "$W/sea_map.png"
cat > "$W/test.cfg" <<CFG
[game_creation]
map_x = 8
map_y = 8
landscape = temperate
starting_year = 2020
amount_of_rivers = 0
heightmap_height = 15
custom_town_number = 1
[difficulty]
number_towns = 4
industry_density = 0
max_no_competitors = 0
competitor_speed = 4
vehicle_breakdowns = 0
infinite_money = true
[economy]
max_town_heightlevel = 2
day_length_factor = 1
[vehicle]
never_expire_vehicles = true
[order]
no_servicing_if_no_breakdowns = true
[gui]
autosave_interval = 0
[newgrf]
peeps_industries.grf =
peeps_ships.grf =
CFG
{
	echo "peeps_drivers waive"
	echo "peeps_shipdepth set 0 0 255 255 200"
	echo "peeps_shipdepth set 36 116 50 155 35"
	echo "start_ai ShipDepth scene=1"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"
lines=$'getdate\ncheck_caches\npeeps_shipdepth\npeeps_waiting BargeQuay WOOD 400\npeeps_waiting BargeQuay OIL_ 400\npeeps_waiting BargeQuay GOOD 2000'
month_scripts "$W/scripts" "$months" "$lines" $'save barges\nquit'

(cd "$W" && exec timeout 900 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/sea_map.png" -G 7 -d "script=5,misc=1" > run.log 2>&1) &
game=$!
kill_on_exit $game
status=0
wait $game || status=$?
KILL_ON_EXIT=
echo "barges: game exit $status"
drop_binary "$W"
python3 "$here/barges_check.py" "$W"
