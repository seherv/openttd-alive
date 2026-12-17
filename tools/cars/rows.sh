#!/usr/bin/env bash
# rows.sh <work dir>: plays every row of the private car blueprint (docs/design/private-cars.md) on the standing save
# and prints a line a row. Three runs: a month with a mishap for each row that play does not bring by itself, a load of
# a save taken with cars in every phase, and a load of that save with a vehicle set from before the cars (CARS_OLD_SET,
# rows 27 and 34 are skipped without it). PEEPS_BINARY picks the game.
set -euo pipefail
cd "$(dirname "$0")/../.."
source tools/testlib.sh
root=$(realpath -m "$1")
fresh_dir "$root"

# play <name> <save> <start lines> <month lines>: one month of single player into $root/<name>/trace.txt.
play() {
	local dir=$root/$1 save=$2 binary
	mkdir -p "$dir/scripts" "$dir/save"
	copy_grfs "$dir"
	if [ -n "${set_file:-}" ]; then cp "$set_file" "$dir/newgrf/peeps_road_vehicles.grf"; fi
	binary=$(game_binary "$dir")
	cp "$TESTBASE/x.cfg" "$dir/x.cfg"
	printf '%s\n' "setting economy.day_length_factor 76" "script trace.txt" "peeps_cars trace on" "$3" \
		"schedule on-next-calendar-month scripts/m1.scr" > "$dir/scripts/game_start.scr"
	printf '%s\n' "peeps_cars trace off" "peeps_cars" "peeps_cars owners" "peeps_info" "peeps_check" "script" "quit" \
		> "$dir/scripts/m1.scr"
	(cd "$dir" && PEEPS_TEST=1 timeout 900 "$binary" -x -c "$dir/x.cfg" -g "$save" -v null:until_exit -s null -m null \
		> "$dir/run.log" 2>&1) || echo "$1: the game ended with code $?" | tee -a "$root/faults.txt"
	drop_binary "$dir"
}

# add <first tick> <last tick> <step> <row>...: tries each row on one more car at each of those ticks.
add() {
	local ticks row
	for ((ticks = $1; ticks <= $2; ticks += $3)); do
		for row in "${@:4}"; do steps+=$'\n'"peeps_later $ticks peeps_cars case $row"; done
	done
}

# Ticks from the standing save's 01:00: to work from 12000, lunch from 21000, home from 28000, evenings out from 32000,
# and the next morning from 55000.
steps="peeps_cars owners"
# The save's stores are near empty, and nobody drives to an empty one.
for label in BRED DAIR MEAT VEG_ GOOD CLTH FURN MEDS; do steps+=$'\n'"peeps_feed all $label 20000"; done
add 200 200 1 11
add 600 4800 200 11b
add 13000 16500 500 29
add 20000 25000 500 13
for ((ticks = 20100; ticks <= 26000; ticks += 200)); do steps+=$'\n'"peeps_later $ticks peeps_cars"; done
# Tears up a kerb well before row 28 tears up whole streets, or both hit one town.
add 20500 21500 500 28b
add 26000 28000 1000 28
add 33000 41000 500 31
add 34000 38000 2000 25 26 27 27c 30 32 35
add 38000 40000 1000 31b
steps+="
peeps_later 57000 peeps_cars hold on
peeps_later 58000 save mixed
peeps_later 59200 peeps_cars hold off"
"${PEEPS_BINARY:-jgrpp/build/openttd}" -q "$TESTBASE/standing.sav" | sed -n 's/.*Feature: peeps = //p' > "$root/save_version.txt"
play month "$TESTBASE/standing.sav" "$steps"

# A new file, so the second run's save starts with cars waiting, driving, parked and lifts.
play load "$root/month/save/mixed.sav" "peeps_cars"
if [ -n "${CARS_OLD_SET:-}" ]; then
	set_file=$(realpath "$CARS_OLD_SET")
	play oldset "$root/month/save/mixed.sav" "peeps_cars"
fi
python3 tools/cars/rows.py "$root"
[ ! -e "$root/faults.txt" ]
