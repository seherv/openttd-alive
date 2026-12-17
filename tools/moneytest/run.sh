#!/usr/bin/env bash
# Usage: run.sh <work dir> [months]. Plays a new 512x512 temperate map from 1950 at day length 28 with the economy,
# store, road vehicle and train sets and the MoneyTest AI headless, at medium construction and vehicle costs, where the
# money table's figures hold. The AI logs start money, prices and every buildable engine, prices rail stations built and
# joined in several ways, builds the money table's road trial of box trucks and train line of Gravitas with hoppers from
# the biggest towns with room (DESIGN.md Money), and times its trucks full loading goods and its train coal, which each
# month script hands the far stations. Prints the AI's lines, leaves the month logs m<N>.txt, with each vehicle's fuel,
# and save/end.sav. check.py judges the result, which needs 3 months or more. Run make in vehicleset/ and trainset/
# first. PEEPS_BINARY picks a frozen game, else it freezes the live build.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
months=${2:-6}

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai"
copy_grfs "$W"
for grf in "$ROOT/vehicleset/build/peeps_road_vehicles.grf" "$ROOT/trainset/build/peeps_trains.grf"; do
	[ -f "$grf" ] || { echo "$grf is missing: run make in vehicleset and trainset" >&2; exit 1; }
	cp "$grf" "$W/newgrf/"
done
binary=$(game_binary "$W")
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/MoneyTest" "$W/ai/"
cat > "$W/test.cfg" <<CFG
[game_creation]
map_x = 9
map_y = 9
landscape = temperate
starting_year = 1950
[difficulty]
number_towns = 0
industry_density = 1
max_no_competitors = 0
competitor_speed = 4
construction_cost = 1
vehicle_costs = 1
terrain_type = 0
quantity_sea_lakes = 0
[economy]
day_length_factor = 28
[gui]
autosave_interval = 0
[newgrf]
peeps_industries.grf =
peeps_houses.grf =
peeps_road_vehicles.grf =
peeps_trains.grf =
CFG
# The table measures vehicle money, and drivers' wages are their own line. `peeps_drivers waive` lets vehicles leave
# without drivers, since the depots in town may have no home in reach.
{
	echo "peeps_drivers waive"
	echo "script m0.txt"
	echo "peeps_money"
	echo "script"
	echo "start_ai MoneyTest"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"
supply=$'peeps_supply station TrialFar GOOD 5000\npeeps_supply station LineFar COAL 2000'
month_scripts "$W/scripts" "$months" $'getdate\npeeps_money lines\npeeps_fuel all\ncompanies' $'save end\nquit' \
	"$(for k in $(seq 1 "$months"); do printf '%s\n' "$supply" | sed "s/^/$k /"; done)"

(cd "$W" && exec timeout 1200 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g -G 42 -d script=5 > run.log 2>&1) &
game=$!
kill_on_exit $game
status=0
wait $game || status=$?
KILL_ON_EXIT=
drop_binary "$W"
echo "moneytest: game exit $status"
grep MONEYTEST "$W/run.log" | sed 's/.*MONEYTEST //'
