#!/usr/bin/env bash
# Usage: run.sh <work dir> [months]. Plays a new flat 256x256 temperate map from 2000 at day length 1 with Road Hog and
# the TurnTest AI headless. The AI builds one row per scenario, each with stops whose next one lies behind the vehicle,
# and logs every turn, trip and stuck vehicle (TurnTest/main.nut). The month scripts build the road waypoints scripts
# cannot, and log peeps_uturns and check_caches, which reports a road stop whose occupancy counts disagree with the
# vehicles in it. check.py judges the result.
# PEEPS_BINARY picks a frozen game, else it freezes the live build. TURN_PENALTY sets pf.yapf.road_reverse_penalty.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
months=${2:-4}

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai"
binary=$(game_binary "$W")
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/TurnTest" "$W/ai/"
penalty_line=""
[ -n "${TURN_PENALTY:-}" ] && penalty_line="yapf.road_reverse_penalty = $TURN_PENALTY"
cat > "$W/test.cfg" <<CFG
[game_creation]
map_x = 8
map_y = 8
landscape = temperate
starting_year = 2000
land_generator = 0
amount_of_rivers = 0
custom_town_number = 1
[difficulty]
number_towns = 4
industry_density = 0
max_no_competitors = 0
competitor_speed = 4
terrain_type = 0
quantity_sea_lakes = 0
infinite_money = true
[economy]
day_length_factor = 1
[vehicle]
never_expire_vehicles = true
max_roadveh = 5000
[pf]
$penalty_line
[gui]
autosave_interval = 0
[newgrf]
9787eafe-road_hog_buses_trucks_trams-1.4.1.tar/road_hog-1.4.1/road-hog.grf =
CFG
# Roads are under test: `peeps_drivers waive` lets vehicles leave without drivers, as a depot can have no home in reach.
{
	echo "peeps_drivers waive"
	echo "start_ai TurnTest"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"
month_scripts "$W/scripts" "$months" $'getdate\npeeps_uturns\ncheck_caches' $'peeps_uturns list\nquit' \
	$'2 script waypoints.txt\n2 peeps_roadwaypoint 1 50 82 x\n2 peeps_roadwaypoint 1 35 82 x\n2 script'

(cd "$W" && exec timeout 1200 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g -G 7 -d script=5 > run.log 2>&1) &
game=$!
kill_on_exit $game
status=0
wait $game || status=$?
KILL_ON_EXIT=
drop_binary "$W"
echo "uturn: game exit $status"
