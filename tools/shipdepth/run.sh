#!/usr/bin/env bash
# Usage: run.sh <work dir> [months]. Plays the ship pace sea scene with a terrace for a lock (depth_map.py) and depths
# carved by peeps_shipdepth: all water 20 m, a 4 m sand bank across the open sea, a 3.5 m shoal inlet, a 5 m quay with
# one 10 m tile where a freighter loads, a 9 m quay ringed by 7 m water where four freighters load capped, and a 20 m
# quay whose three freighters sail on past a stop that unloads nothing, through a buoy in a 6 m pocket, or with an order
# put in while they load. Two more freighters load on 20 m water: one runs a milk run through a stop that does not take
# its wood, one is nearly full when the 9 m quay is put in as its next stop. A lock climbs from the sea to a 4 m canal. The ShipDepth AI runs a ferry and deep freighters
# over them (ShipDepth/main.nut), check.py reads which way each sailed and which got lost. 40 untracked copies join
# late, and each month times every ship's path search. The end save, save/shipdepth.sav, has signs on the bank's outline
# and along the deep ship's way round it, for screenshots.
# With "dredge" as the third argument the AI company digs lanes through peeps_dredge too (dredge_steps.sh): a lane
# through the 9 m quay's 7 m ring lets its capped freighters load full, a lane meets the terraform limit, a lane meets no
# money, the refusals, a ring dug under a freighter that waits capped for a full load, and a save that a second run
# loads. dredge_check.py reads it.
# PEEPS_BINARY picks a frozen game, else it freezes the live build.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
months=${2:-5}
mode=${3:-}
debug_misc=1
if [ "$mode" = dredge ]; then
	debug_misc=3
	source "$here/dredge_steps.sh"
fi

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf"
cp "$ROOT/shipset/build/peeps_ships.grf" "$W/newgrf/"
binary=$(game_binary "$W")
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/ShipDepth" "$W/ai/"
[ "$mode" = dredge ] && cp -r "$TOOLS/roadset/diagonal_show/BendsIdle" "$W/ai/"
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
max_ships = 500
[order]
no_servicing_if_no_breakdowns = true
[gui]
autosave_interval = 0
lost_vehicle_warn = true
[newgrf]
peeps_ships.grf =
CFG
{
	echo "peeps_drivers waive"
	echo "peeps_shipdepth set 0 0 255 255 200"
	echo "peeps_shipdepth set 76 18 84 60 40"
	echo "peeps_shipdepth set 36 116 50 155 35"
	echo "peeps_shipdepth set 128 92 141 108 50"
	echo "peeps_shipdepth set 138 100 138 100 100"
	echo "peeps_shipdepth set 118 62 141 84 70"
	echo "peeps_shipdepth set 132 66 141 76 90"
	echo "peeps_shipdepth set 100 100 112 112 60"
	if [ "$mode" = dredge ]; then
		echo "$DREDGE_RING"
		echo "start_ai ShipDepth scene=3"
		echo "$DREDGE_START"
	else
		echo "start_ai ShipDepth"
	fi
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"
lines=$'getdate\ncheck_caches\npeeps_shipdepth\npeeps_shipdepth path 10\npeeps_waiting DepthQuay GOOD 400\npeeps_waiting CapQuay WOOD 400\npeeps_waiting CapQuay STEL 400\npeeps_waiting DeepQuay WOOD 400\npeeps_waiting MilkQuay WOOD 400\npeeps_waiting MilkStop WOOD 400\npeeps_waiting OverQuay WOOD 400\npeeps_waiting KeptQuay WOOD 400'
if [ "$mode" = dredge ]; then
	month_scripts "$W/scripts" "$months" "$lines"$'\n'"$DREDGE_LINES" $'save shipdepth\nquit' "$DREDGE_STEPS"
else
	month_scripts "$W/scripts" "$months" "$lines" $'save shipdepth\nquit'
fi

(cd "$W" && exec timeout 1200 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/sea_map.png" -G 7 -d "script=5,misc=$debug_misc" > run.log 2>&1) &
game=$!
kill_on_exit $game
status=0
wait $game || status=$?
KILL_ON_EXIT=
echo "shipdepth: game exit $status"
if [ "$mode" = dredge ] && [ -s "$W/save/dredge_mid.sav" ]; then
	dredge_reload_scripts "$W/scripts"
	(cd "$W" && exec timeout 600 "$binary" -x -c "$W/test.cfg" -g "$W/save/dredge_mid.sav" -v null:until_exit -s null -m null -d misc=3 > "$W/reload.log" 2>&1) &
	game=$!
	kill_on_exit $game
	reload_status=0
	wait $game || reload_status=$?
	KILL_ON_EXIT=
	echo "shipdepth: reload exit $reload_status"
fi
drop_binary "$W"
