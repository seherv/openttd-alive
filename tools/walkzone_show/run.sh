#!/usr/bin/env bash
# Usage: run.sh <work dir> <binary>. Plays a new flat 256x256 temperate map from 2020 with one town and the project
# sets headless for 2 months, while the WalkShow AI builds the walk zone scene east of the town (WalkShow/main.nut): a bus stop
# beside a railway with a level crossing and a road bridge, a rail station, a lorry-only stop, a canal and a rail
# platform joined to a bus stop. The end save, save/walkshow.sav, is what shots.py and walks.py load, and the WALKSHOW
# lines of run.log name each part's station and tile.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai"
copy_grfs "$W"
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/WalkShow" "$W/ai/"
cat > "$W/test.cfg" <<CFG
[game_creation]
map_x = 8
map_y = 8
landscape = temperate
starting_year = 2020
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
town_council_tolerance = 3
[economy]
day_length_factor = 1
larger_towns = 1
initial_city_size = 2
[vehicle]
never_expire_vehicles = true
road_side = right
[locale]
currency = EUR
[gui]
autosave_interval = 0
[newgrf]
peeps_industries.grf =
peeps_houses.grf =
peeps_roads.grf =
peeps_road_vehicles.grf =
CFG
{
	echo "start_ai WalkShow"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"
month_scripts "$W/scripts" 2 'getdate' $'save walkshow\nquit'

(cd "$W" && exec timeout 600 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g -G "${SEED:-5}" -d script=5 > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=
grep -h "WALKSHOW" "$W/run.log" | sed 's/.*WALKSHOW /walkshow: /'
[ -f "$W/save/walkshow.sav" ] || { echo "walkshow: no end save"; exit 1; }
