#!/usr/bin/env bash
# Usage: run.sh <work dir> [months]. Plays the flat 256x256 scene map (testlib.sh scene_map) from 2020 at day length 16
# with our sets headless, breakdowns and random crashes off, drivers waived. Before the first tick peeps_paxline builds
# two small modular airports 80 tiles apart (station 0 at 58,58 with a runway along x, station 1 at 58,138 with one
# along y) and a line of 5 planes, and station 0's straight runway is swapped for an 8 piece diagonal one. The wind
# stays from SW until month 3 turns it to NE. Month 2 sends a taxiing plane to its hangar and starts it again there.
# Month 4 tries to remove station 0's diagonal runway under a plane that just touched down (a rollout with 9 path
# tiles, which only that runway's long way to the stands gives). Month 5 crashes the next plane to roll out. Each
# month logs planes, holds and wind to m<N>.txt, the watches log to their own files, the end save is save/planes.sav,
# and a second game loads it and logs reload.txt. check.py judges the result.
# PEEPS_BINARY picks a frozen game, else it freezes the live build.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
months=${2:-6}
# The crash comes in month 5 and its check reads month 6.
(( months >= 6 )) || { echo "planes: run at least 6 months, the crash check reads month 6" >&2; exit 2; }

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save"
copy_grfs "$W"
binary=$(game_binary "$W")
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
[difficulty]
number_towns = 4
industry_density = 0
max_no_competitors = 0
competitor_speed = 4
vehicle_breakdowns = 0
infinite_money = true
[economy]
max_town_heightlevel = 2
day_length_factor = 16
[vehicle]
plane_crashes = 0
never_expire_vehicles = true
[order]
no_servicing_if_no_breakdowns = true
[gui]
autosave_interval = 0
[newgrf]
peeps_industries.grf =
peeps_houses.grf =
peeps_roads.grf =
peeps_road_vehicles.grf =
peeps_trains.grf =
peeps_ships.grf =
peeps_aircraft.grf =
CFG
# The airports stand far from the town, whose homes would have to be in walking reach for crews, and crews are not
# under test here. The planes still sit in their hangars, so the runway swap never meets one.
cat > "$W/scripts/game_start.scr" <<'SCR'
script setup.txt
peeps_drivers waive
peeps_airport wind sw 100000000
peeps_paxline 60 60 60 140 5
peeps_airport 1 build taxiway 62 59 62 59
peeps_airport 1 build runway 62 60 66 63 left
peeps_airport 1 remove runway 58 58 61 58
peeps_airport info
peeps_airport holds
peeps_airport wind
script
schedule on-next-calendar-month scripts/m1.scr
SCR
# A 'when' line runs once a plane is in that phase with that many path tiles, not before the ticks given.
steps='2 peeps_airport when taxi 2 "script depot.txt; peeps_airport 1 depot taxi; peeps_airport planes; script"
2 peeps_airport when hangar 0 "script hangar.txt; peeps_airport planes; peeps_airport holds; peeps_airport 1 startstop hangar; script" 100
2 peeps_airport after 12000 "script hangar_after.txt; peeps_airport holds; script"
3 script turn.txt
3 peeps_airport wind ne 100000000
3 script
4 peeps_airport when rollout 9 "script refuse.txt; peeps_airport 1 remove runway 62 60 66 63 left; peeps_airport holds; script"
4 peeps_airport after 18000 "script refuse_after.txt; peeps_airport holds; peeps_airport info; script"
5 peeps_airport when rollout 0 "script crash.txt; peeps_airport crash rollout; peeps_airport holds; script"
5 peeps_airport after 18000 "script crash_after.txt; peeps_airport holds; peeps_airport planes; script"'
month_scripts "$W/scripts" "$months" $'getdate\npeeps_airport planes\npeeps_airport holds\npeeps_airport wind' $'save planes\nquit' "$steps"

start=$(date +%s)
(cd "$W" && exec timeout 600 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-7}" > run.log 2>&1) &
game=$!
kill_on_exit $game
status=0
wait $game || status=$?
KILL_ON_EXIT=
echo "planes: $(( $(date +%s) - start )) s, game exit $status"

# The load rebuilds every hold from the saved paths, so the first tick's holds must match the end month's.
reload_status=0
if [ -f "$W/save/planes.sav" ]; then
	printf 'script reload.txt\npeeps_airport planes\npeeps_airport holds\nscript\nquit\n' > "$W/scripts/game_start.scr"
	(cd "$W" && exec timeout 120 "$binary" -x -c "$W/test.cfg" -g "$W/save/planes.sav" -v null:until_exit -s null -m null > reload.log 2>&1) &
	game=$!
	kill_on_exit $game
	wait $game || reload_status=$?
	KILL_ON_EXIT=
	echo "reload: game exit $reload_status"
fi
drop_binary "$W"
python3 -I "$here/check.py" "$W" --months "$months" --exit "$status" --reload-exit "$reload_status"
