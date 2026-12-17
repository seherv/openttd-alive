#!/usr/bin/env bash
# Usage: run.sh <work dir> [months]. Plays a flat 256x256 temperate map from 2020 with one fast-growing town, driving on
# the right, headless with the mod's industry, road vehicle and road sets and the DeepBayShow AI, which builds bus and
# truck yards, fills them and tries the inputs the yard rules refuse (DeepBayShow/main.nut). Each month logs
# peeps_yards to m<N>.txt. It prints each yard stop's hold and fails on a try that came out other than expected, a road
# leading into a yard's head, or a stuck vehicle. shots.py loads the end save, save/deepbay.sav, and run.log names the
# scene box. PEEPS_BINARY picks a frozen game, else the script freezes the live build.
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
months=${2:-6}

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf"
for grf in "$ROOT/industryset/build/peeps_industries.grf" "$ROOT/vehicleset/build/peeps_road_vehicles.grf" "$ROOT/roadset/build/peeps_roads.grf"; do
	[ -f "$grf" ] || { echo "$grf is missing: run make in industryset, vehicleset and roadset" >&2; exit 1; }
	cp "$grf" "$W/newgrf/"
done
binary=$(game_binary "$W")
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/DeepBayShow" "$W/ai/"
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
tree_placer = 0
[difficulty]
number_towns = 4
industry_density = 0
max_no_competitors = 0
competitor_speed = 4
terrain_type = 1
quantity_sea_lakes = 4
infinite_money = true
[economy]
day_length_factor = 1
town_growth_rate = 4
[vehicle]
never_expire_vehicles = true
road_side = right
[locale]
currency = EUR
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
	echo "start_ai DeepBayShow"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"
month_scripts "$W/scripts" "$months" $'getdate\npeeps_yards' $'save deepbay\nquit'

(cd "$W" && exec timeout 600 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g -G "${SEED:-5}" -d script=5 > run.log 2>&1) &
game=$!
kill_on_exit $game
status=0
wait $game || status=$?
KILL_ON_EXIT=
drop_binary "$W"
grep -h "DEEPBAYSHOW" "$W/run.log" | grep -v "DEEPBAYSHOW try" | sed 's/.*DEEPBAYSHOW /deepbay: /' || true
[ "$status" -eq 0 ] || { echo "deepbay: game exited $status"; exit 1; }
[ -f "$W/save/deepbay.sav" ] || { echo "deepbay: no end save"; exit 1; }
failed=0
if ! grep -q "DEEPBAYSHOW built" "$W/run.log" || grep -q "DEEPBAYSHOW fail" "$W/run.log"; then
	echo "deepbay: the scene is incomplete"
	failed=1
fi
# What each try should come to: the yard grows to 4 deep at either end, and nothing leads into a head.
declare -A expect=(
	[extend_head_3]=ok [extend_head_4]=ok [extend_head_5]=refused
	[off_street]=ok [extend_entry]=ok [extend_head_after_entry]=ok [extend_head_after_entry_4]=ok [extend_head_after_entry_5]=refused
	[remove_middle]=ok [road_to_head]=refused [road_full_beside_head]=refused [road_away_from_head]=ok
	[depot_into_head]=refused [stop_beside_head]=refused [yard_into_head]=refused [bridge_into_head]=refused
	[drive_through_on_yard]=refused [oneway_on_yard]=refused [tram_on_yard]=refused
	[head_meets_road]=refused [head_meets_stop]=refused [head_meets_head]=refused [join_other_facing]=refused
	[road_away_on_slope]=refused [rail_over_half_road]=refused [road_half_over_rail]=refused [yard_onto_yard]=refused
	[yard_over_tunnel_from_head]=ok [script_front_tile]=ok
	[bridge3_then_truck_yard]=ok [bridge2_then_truck_yard]="refused ERR_BRIDGE_TOO_LOW" [bridge2_then_bus_yard]=ok
	[bridge1_then_bus_yard]="refused ERR_BRIDGE_TOO_LOW" [truck_yard_then_bridge2]="refused ERR_BRIDGE_TOO_LOW"
	[truck_yard_then_bridge3]=ok [bus_yard_then_bridge1]="refused ERR_BRIDGE_TOO_LOW" [bus_yard_then_bridge2]=ok
	[bridge1_then_layby]="refused ERR_BRIDGE_TOO_LOW" [bridge2_then_layby]=ok [layby_then_bridge1]="refused ERR_BRIDGE_TOO_LOW"
	[bridge1_then_tram_stop]=ok [road_onto_tram_stop_bridge1]="refused ERR_BRIDGE_TOO_LOW"
)
declare -A seen=()
# An expectation that names an error also checks the refusal's reason.
while read -r name result rest; do
	seen[$name]=1
	mark=pass
	want=${expect[$name]:-}
	got=$result
	[[ $want == *" "* ]] && got="$result ${rest%% *}"
	[ "$want" = "$got" ] || { mark=FAIL; failed=1; }
	echo "deepbay try: $mark $name $result $rest"
done < <(grep -h "DEEPBAYSHOW try" "$W/run.log" | sed 's/.*DEEPBAYSHOW try //')
for name in "${!expect[@]}"; do
	[ -n "${seen[$name]:-}" ] || { echo "deepbay try: FAIL $name never ran"; failed=1; }
done
last="$W/m$months.txt"
grep -h "^yards," "$last" | sed 's/^/deepbay end: /'
grep -h "^yard,bay," "$last" | sed 's/^/deepbay end: /'
if grep -q "^yard,head_meet," "$W"/m*.txt; then
	echo "deepbay: a road leads into a yard's head"
	grep -h "^yard,head_meet," "$W"/m*.txt | sort -u
	failed=1
fi
# A vehicle blocked for over 1400 ticks is stuck, since at 1480 the game lets it drive through the one ahead.
stuck=$(awk -F, '$1 == "yard" && $2 == "veh" && $21 > 1400' "$last")
if [ -n "$stuck" ]; then
	echo "deepbay: stuck vehicles"
	echo "$stuck"
	failed=1
fi
exit $failed
