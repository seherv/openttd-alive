#!/usr/bin/env bash
# make_standing.sh <work dir> [out save]: builds the standing test save, by default over tools/testbase/standing.sav
# (docs/design/testing-ais.md). A new 1024 map from SEED in 2020 at day length 76 under the user's land settings and
# the town settings the old save had (normal town count, 1 city in 3, initial city size 10, fast growth), with ITL Houses,
# all our sets (built first, as copy_grfs copies them) and infinite money. Company 1 is human, for SYNC_JOIN, and companies
# 2 to 4 run PeepsAI's city role over the 24 biggest towns, its link role and its freight role. Seed 3 gives the link
# role 3 rail pairs and the freight role coal, clothes and a medicine chain besides food. Plays MONTHS months (the plans
# finish in the second), then sets every founding size to 99% of its town, so towns grow and burn power, and saves.
# Each month logs getdate, peeps_info, peeps_check, peeps_farm check and companies to m<N>.txt, and ai.log keeps PeepsAI's
# lines. Fails unless all three plans finished and the last month's farms keep their field rules. Prints its run time
# and the last month's traffic.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"

D=$(realpath -m "$1")
OUT=$(realpath -m "${2:-$TESTBASE/standing.sav}")
SEED=${SEED:-3}
MONTHS=${MONTHS:-6}

fresh_dir "$D"
mkdir -p "$D/scripts" "$D/save"
copy_grfs "$D"
binary=$(game_binary "$D")
cat > "$D/x.cfg" <<'CFG'
[game_creation]
map_x = 10
map_y = 10
land_generator = 1
tgen_smoothness = 1
variety = 4
water_borders = 0
amount_of_rivers = 2
landscape = temperate
starting_year = 2020
[construction]
freeform_edges = true
map_edge_mode = 0
map_height_limit = 30
[difficulty]
terrain_type = 2
quantity_sea_lakes = 1
number_towns = 2
industry_density = 4
infinite_money = true
# The companies are started by name below. Any more would be random AIs, the stock ones included.
max_no_competitors = 0
[economy]
larger_towns = 3
initial_city_size = 10
town_growth_rate = 4
town_layout = 1
day_length_factor = 76
[vehicle]
road_side = right
max_roadveh = 5000
[linkgraph]
distribution_pax = 2
distribution_mail = 1
distribution_armoured = 1
distribution_default = 1
recalc_interval = 4
recalc_time = 16
[gui]
autosave = off
autosave_interval = 0
[newgrf]
54540301-itl_houses-2.3.tar/itl_houses-2.3/itl_houses.grf =
peeps_industries.grf =
peeps_houses.grf =
peeps_roads.grf =
peeps_road_vehicles.grf =
peeps_trains.grf =
peeps_ships.grf =
peeps_aircraft.grf =
CFG
# A headless new game has no company of its own, so company 1 starts as an AI and is taken over before its script runs.
cat > "$D/scripts/game_start.scr" <<'SCR'
start_ai PeepsAI
peeps_line human 1
start_ai PeepsAI role=0,towns=24
start_ai PeepsAI role=1
start_ai PeepsAI role=2
schedule on-next-calendar-month scripts/m1.scr
SCR
month_scripts "$D/scripts" "$MONTHS" $'getdate\npeeps_info\npeeps_check\npeeps_farm check\ncompanies' $'peeps_founding all 99\nsave standing\nquit'

start=$(date +%s)
(cd "$D" && exec timeout "${MAKE_TIMEOUT:-10800}" "$binary" -x -c "$D/x.cfg" -g -G "$SEED" -v null:until_exit -s null -m null -d script=5 > "$D/run.log" 2>&1) &
game=$!
kill_on_exit $game
status=0
wait $game || status=$?
KILL_ON_EXIT=
drop_binary "$D"
grep -a 'PEEPSAI' "$D/run.log" > "$D/ai.log" || true
echo "make_standing: $(( $(date +%s) - start )) s for $MONTHS months from seed $SEED, game exit $status"
if [ "$status" -ne 0 ] || [ ! -f "$D/save/standing.sav" ]; then
	echo "make_standing: no save, see $D/run.log" >&2
	exit 1
fi
if ai_fallback "$D/run.log"; then
	echo "make_standing: PeepsAI did not load, see $D/run.log" >&2
	exit 1
fi
for role in city link freight; do
	if ! grep -q "$role plan done" "$D/ai.log"; then
		echo "make_standing: the $role plan never finished, raise MONTHS or see $D/ai.log" >&2
		exit 1
	fi
done
if ! grep -q 'farm,check,ok' "$D/m$MONTHS.txt"; then
	echo "make_standing: farm fields break their rules, see $D/m$MONTHS.txt" >&2
	exit 1
fi
grep -h 'plan done' "$D/ai.log" || true
grep -h -E 'boarded|^Peep ledger' "$D/m$MONTHS.txt" || true
cp "$D/save/standing.sav" "$OUT"
echo "make_standing: wrote $OUT"
