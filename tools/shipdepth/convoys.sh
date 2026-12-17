#!/usr/bin/env bash
# Usage: convoys.sh <work dir> [months]. Plays the push convoys on the ship depth scene's map (depth_map.py), the inlet
# at 4.5 m as a river. Month 1 builds, as the AI's company, a mouth station on the sea's south shore with a 2-tile and
# two 3-tile quays, and a 3-tile quay up the inlet. ShipDepth with scene=2 runs the convoys between them (main.nut
# CONVOY_ROUTES). The set is a test copy (convoy_set.py) with a 3-hold hovercraft and a 1-hold Europa barge. Month 3
# saves save/convoys_mid.sav, which a second run reloads. convoys_check.py reads both runs.
# PEEPS_BINARY picks a frozen game, else it freezes the live build.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
months=${2:-8}

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf" "$W/set"
cp "$ROOT/industryset/build/peeps_industries.grf" "$W/newgrf/"
python3 "$here/convoy_set.py" "$ROOT/shipset/build/peeps_ships.nml" "$W/set/peeps_ships.nml"
(cd "$ROOT/shipset" && uvx --from nml==0.9.0 nmlc -c --cache-dir="$W/set/cache" --lang-dir=lang --grf="$W/newgrf/peeps_ships.grf" "$W/set/peeps_ships.nml" > "$W/set/nmlc.log" 2>&1)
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
# Company 1 is the AI's. Station 0 is the mouth, station 1 the inland quay. Vehicle 0 is convoy_2 and vehicle 6
# convoy_depot, by build order, with one index a hold.
{
	echo "peeps_drivers waive"
	echo "peeps_shipdepth set 0 0 255 255 200"
	echo "peeps_shipdepth set 36 116 50 155 45"
	echo "start_ai ShipDepth scene=2"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"
lines=$'getdate\ncheck_caches\npeeps_check\npeeps_shipdepth\npeeps_quay ships\npeeps_waiting 0 COAL 400\npeeps_waiting 0 GRAI 4000\npeeps_waiting 0 IORE 800'
steps='1 script quays.txt
1 peeps_quay 1 quay 50 120 51 120 auto new
1 peeps_quay 1 quay 54 120 56 120 auto 0
1 peeps_quay 1 quay 59 120 61 120 auto 0
1 peeps_quay 1 quay 39 139 39 141 auto new
1 peeps_shipdepth refit 0 2 GRAI
1 script
3 save convoys_mid'
# convoy_depot's second hold goes to sand once it waits in its depot loaded, so each month tries.
for month in $(seq 2 "$months"); do
	steps+=$'\n'"$month peeps_shipdepth refit 6 2 SAND"
done
month_scripts "$W/scripts" "$months" "$lines" $'save convoys\nquit' "$steps"

(cd "$W" && exec timeout 900 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/sea_map.png" -G 7 -d "script=5,misc=3" > run.log 2>&1) &
game=$!
kill_on_exit $game
status=0
wait $game || status=$?
KILL_ON_EXIT=
echo "convoys: game exit $status"
if [ -s "$W/save/convoys_mid.sav" ]; then
	{
		echo "script r0.txt"
		echo "getdate"
		echo "peeps_shipdepth"
		echo "script"
		echo "schedule on-next-calendar-month scripts/r1.scr"
	} > "$W/scripts/game_start.scr"
	printf 'script r1.txt\ngetdate\ncheck_caches\npeeps_check\npeeps_shipdepth\nscript\nquit\n' > "$W/scripts/r1.scr"
	(cd "$W" && exec timeout 600 "$binary" -x -c "$W/test.cfg" -g "$W/save/convoys_mid.sav" -v null:until_exit -s null -m null > "$W/reload.log" 2>&1) &
	game=$!
	kill_on_exit $game
	reload_status=0
	wait $game || reload_status=$?
	KILL_ON_EXIT=
	echo "convoys: reload exit $reload_status"
fi
drop_binary "$W"
python3 "$here/convoys_check.py" "$W"
