#!/usr/bin/env bash
# Usage: run.sh <work dir> [months]. Plays the sea scene (sea_map.py) from 2020 at day length 1 with the ship set and
# the ShipPace AI headless, breakdowns off. The AI docks the routes in its ROUTES list (ShipPace/main.nut) and logs each
# trip's ticks from dock to dock. check.py turns them into ticks a tile, checks the berths and compares two runs. The
# end save, save/shippace.sav, serves screenshots.
# PEEPS_BINARY picks a frozen game, else it freezes the live build.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
months=${2:-24}

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf"
cp "$ROOT/shipset/build/peeps_ships.grf" "$W/newgrf/"
binary=$(game_binary "$W")
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/ShipPace" "$W/ai/"
PYTHONPATH="$TOOLS" python3 "$here/sea_map.py" "$W/sea_map.png"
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
[newgrf]
peeps_ships.grf =
CFG
# Ships are under test: `peeps_drivers waive` lets them leave without crews, as the docks have no homes in reach.
# Pace and berths are under test, not depth: all water is 20 m, or the shore's shallows keep the ferries off their docks.
{
	echo "peeps_drivers waive"
	echo "peeps_shipdepth set 0 0 255 255 200"
	echo "start_ai ShipPace"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"
# One load a month at each feeder's port, so the full-load barge it feeds waits long enough to yield its dock.
month_scripts "$W/scripts" "$months" $'getdate\ncheck_caches\npeeps_waiting ShipPaceFeed COAL 65\npeeps_waiting ShipPaceFeed2 PASS 100' $'save shippace\nquit'

(cd "$W" && exec timeout 1800 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/sea_map.png" -G "${SEED:-7}" -d script=5,misc=3 > run.log 2>&1) &
game=$!
kill_on_exit $game
status=0
wait $game || status=$?
KILL_ON_EXIT=
drop_binary "$W"
echo "shippace: game exit $status"
