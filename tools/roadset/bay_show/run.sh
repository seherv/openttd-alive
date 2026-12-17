#!/usr/bin/env bash
# Usage: run.sh <work dir> [months]. Plays a new flat 256x256 temperate map from 1965 with one 3x3 grid city, the
# mod's industry, road vehicle and road sets and the BayShow AI headless, which puts lay-by stops on the city's straight roads
# of both axes (one tile, and two tiles meeting a junction), on a one-way loop and on a country road where a semi, a
# semi and a truck, and a bus stand loading in truck and bus lay-bys while buses and trucks pass (BayShow/main.nut).
# The end save, save/bayshow.sav, is what shots.py loads, and run.log names each scene's tile.
# PEEPS_BINARY picks a frozen game, else it freezes the live build.
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
months=${2:-2}

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf"
for grf in "$ROOT/industryset/build/peeps_industries.grf" "$ROOT/vehicleset/build/peeps_road_vehicles.grf" "$ROOT/roadset/build/peeps_roads.grf"; do
	[ -f "$grf" ] || { echo "$grf is missing: run make in industryset, vehicleset and roadset" >&2; exit 1; }
	cp "$grf" "$W/newgrf/"
done
binary=$(game_binary "$W")
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/BayShow" "$W/ai/"
cat > "$W/test.cfg" <<CFG
[game_creation]
map_x = 8
map_y = 8
landscape = temperate
starting_year = 1965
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
town_layout = 3
larger_towns = 1
initial_city_size = 2
random_road_reconstruction = 0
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
	echo "start_ai BayShow"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"
month_scripts "$W/scripts" "$months" $'getdate\npeeps_bays' $'save bayshow\nquit'

(cd "$W" && exec timeout 600 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g -G "${SEED:-5}" -d script=5 > run.log 2>&1) &
game=$!
kill_on_exit $game
status=0
wait $game || status=$?
KILL_ON_EXIT=
drop_binary "$W"
grep -h "BAYSHOW" "$W/run.log" | sed 's/.*BAYSHOW /bayshow: /'
[ -f "$W/save/bayshow.sav" ] || { echo "bayshow: no end save"; exit 1; }
