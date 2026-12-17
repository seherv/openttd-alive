#!/usr/bin/env bash
# Usage: regions.sh <work dir> <map bits> [seed]. Generates a map with the user's settings (tools/worldgen/maps.sh) at
# 2^bits a side, then labels every water region afresh with peeps_shipdepth regions, twice, and prints the lines: the
# regions the depth steps split, their memory and the time. PEEPS_BINARY picks a frozen game, else it freezes the build.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"
W=$(realpath -m "${1:?work dir}")
bits=${2:?map bits}
seed=${3:-11}

fresh_dir "$W"
mkdir -p "$W/scripts"
binary=$(game_binary "$W")
cat > "$W/test.cfg" <<CFG
[game_creation]
map_x = $bits
map_y = $bits
land_generator = 1
tgen_smoothness = 1
variety = 4
water_borders = 0
amount_of_rivers = 2
landscape = temperate
starting_year = 2020
[economy]
town_layout = 1
[vehicle]
road_side = right
[construction]
freeform_edges = true
map_edge_mode = 0
map_height_limit = 30
[difficulty]
terrain_type = 2
quantity_sea_lakes = 1
number_towns = 1
industry_density = 4
max_no_competitors = 0
[gui]
autosave_interval = 0
CFG
{
	echo "script regions.txt"
	echo "peeps_depth"
	echo "peeps_shipdepth regions"
	echo "peeps_shipdepth regions"
	echo "script"
	echo "quit"
} > "$W/scripts/game_start.scr"
(cd "$W" && exec timeout 1800 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g -G "$seed" -d map=1 > run.log 2>&1) &
game=$!
kill_on_exit $game
status=0
wait $game || status=$?
KILL_ON_EXIT=
drop_binary "$W"
grep -E "Water depth" "$W/run.log" || true
grep -vE "^Console log" "$W/regions.txt" || true
echo "regions: game exit $status"
