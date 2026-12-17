#!/usr/bin/env bash
# Usage: run.sh <work dir> [months]. Plays a new flat 256x256 temperate map from 2000 at day length 1 with the mod's
# industry and road vehicle sets and the LayByTest AI headless. The AI builds one row per scenario, each a straight road
# with a lay-by stop in the middle, vehicles loading there for set times and traffic past it (LayByTest/main.nut): a row
# with no loader to time free trips, one bus loading in a 1-tile lay-by, 4 buses calling at a 2-tile one, 3 at a 1-tile
# one so the second loads in the lane, a semi in a 1-tile and 3 in a 2-tile truck lay-by, a lay-by beside a T junction
# the first month script lights, a bus that turns back from the lay-by, buses loading on both sides with traffic both
# ways and buses whose next order is the same lay-by again. Each month logs peeps_laybys and check_caches. check.py
# judges the result. The end save, save/laybytest.sav, serves the sync test from a frozen build with LayByTest in its ai/.
# PEEPS_BINARY picks a frozen game, else it freezes the live build.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
months=${2:-4}

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf"
for grf in "$ROOT/industryset/build/peeps_industries.grf" "$ROOT/vehicleset/build/peeps_road_vehicles.grf" "$ROOT/roadset/build/peeps_roads.grf"; do
	[ -f "$grf" ] || { echo "$grf is missing: run make in industryset, vehicleset and roadset" >&2; exit 1; }
	cp "$grf" "$W/newgrf/"
done
binary=$(game_binary "$W")
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/LayByTest" "$W/ai/"
cat > "$W/test.cfg" <<CFG
[game_creation]
map_x = 8
map_y = 8
landscape = temperate
starting_year = 2000
land_generator = 1
water_borders = 0
custom_sea_level = 1
variety = 0
amount_of_rivers = 0
custom_town_number = 1
[difficulty]
number_towns = 4
industry_density = 0
max_no_competitors = 0
competitor_speed = 4
terrain_type = 1
quantity_sea_lakes = 4
infinite_money = true
[construction]
terraform_per_64k_frames = 1073741824
terraform_frame_burst = 32768
clear_per_64k_frames = 1073741824
clear_frame_burst = 32768
[economy]
day_length_factor = 1
[vehicle]
never_expire_vehicles = true
max_roadveh = 5000
[gui]
autosave_interval = 0
[newgrf]
peeps_industries.grf =
peeps_road_vehicles.grf =
peeps_roads.grf =
CFG
# Roads are under test: `peeps_drivers waive` lets vehicles leave without drivers, as a depot can have no home in reach.
{
	echo "peeps_drivers waive"
	echo "start_ai LayByTest"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"

# The light row's junction, one tile past its lay-by: row 6 of LayByTest, from X0 10 and Y0 14, 12 rows apart.
steps=$'1 peeps_lights 1 31 86\n1 peeps_lights reset'
month_scripts "$W/scripts" "$months" $'getdate\npeeps_laybys\ncheck_caches' $'save laybytest\nquit' "$steps"

(cd "$W" && exec timeout 1200 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g -G "${SEED:-7}" -d script=5 > run.log 2>&1) &
game=$!
kill_on_exit $game
status=0
wait $game || status=$?
KILL_ON_EXIT=
drop_binary "$W"
echo "layby: game exit $status"
