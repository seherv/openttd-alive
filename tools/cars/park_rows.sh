#!/usr/bin/env bash
# park_rows.sh <work dir> [stands | council]: plays the rows about where a car stands (docs/design/kerb-cars.md and
# docs/design/tall-blocks.md) and about the council's pay for car parks (docs/design/tall-blocks.md) on the standing save
# and prints a line a row. Each half is two runs: a month with car parks and a mishap for each row that play does not
# bring by itself, and a load of a save taken in it. With no half named, both play. PEEPS_BINARY picks the game.
set -euo pipefail
cd "$(dirname "$0")/../.."
source tools/testlib.sh
root=$(realpath -m "$1")
half=${2:-all}
fresh_dir "$root"

# play <name> <save> <start lines>: one month of single player into $root/<name>/trace.txt.
play() {
	local dir=$root/$1 binary
	mkdir -p "$dir/scripts" "$dir/save"
	copy_grfs "$dir"
	binary=$(game_binary "$dir")
	cp "$TESTBASE/x.cfg" "$dir/x.cfg"
	printf '%s\n' "setting economy.day_length_factor 76" "script trace.txt" "peeps_cars trace on" "$3" \
		"schedule on-next-calendar-month scripts/m1.scr" > "$dir/scripts/game_start.scr"
	printf '%s\n' "peeps_cars trace off" "peeps_cars" "peeps_check" \
		"peeps_later 500 echo mark,month_end" "peeps_later 500 peeps_council 0" "peeps_later 500 script" "peeps_later 501 quit" > "$dir/scripts/m1.scr"
	(cd "$dir" && PEEPS_TEST=1 timeout 900 "$binary" -x -c "$dir/x.cfg" -g "$2" -v null:until_exit -s null -m null \
		> "$dir/run.log" 2>&1) || echo "$1: the game ended with code $?" | tee -a "$root/faults.txt"
	drop_binary "$dir"
}

# at <ticks> <line>: runs a console line that many ticks into the month.
at() { steps+=$'\n'"peeps_later $1 $2"; }

# count <ticks>: where every town's cars stand and who holds which bays at that tick.
count() {
	at "$1" "peeps_parking spots"
	at "$1" "peeps_parking bays"
}

play_stands() {
	# Ticks from the standing save's 01:00: to work from 12000, home from 28000, the next morning from 55000. Every home of
	# town 0 counts as a tall block, so its owners fill a lot and part of two parking houses, then lose the busiest at noon and
	# get three more at 40000. Town 1 gets one lot for the cars that find no kerb.
	steps="peeps_parking tall 0 on
peeps_parking 1 near 0 house 2
peeps_parking 1 near 0 lot 1
peeps_parking 1 near 1 lot 1
peeps_parking tiles"
	for label in BRED DAIR MEAT VEG_ GOOD CLTH FURN MEDS; do steps+=$'\n'"peeps_feed all $label 20000"; done
	for ticks in 10000 10500 11000; do
		at $ticks "peeps_cars case t15"
		at $((ticks + 100)) "peeps_cars case t15b"
		at $((ticks + 200)) "peeps_cars case k23"
		at $((ticks + 300)) "peeps_cars case k23b"
	done
	count 11301
	# A commute pass after the last of them.
	at 13500 "peeps_cars case t15c"
	at 17000 "peeps_cars case t13"
	for ticks in 13000 14000 15000; do at $ticks "peeps_cars case 27"; done
	count 39900
	at 40000 "peeps_parking 1 near 0 house 3"
	at 40001 "peeps_parking tiles"
	for ((ticks = 1000; ticks <= 62000; ticks += 1000)); do count $ticks; done
	# A save with cars waiting, still driving and parked.
	at 56500 "peeps_cars hold on"
	count 57300
	at 57300 "save mixed"
	at 58500 "peeps_cars hold off"
	# Nobody pulls out from 10:00 to 17:45 two days on, so a car that waits in a bay is seen to give up later than one at a
	# kerb, and those still waiting then leave together.
	at 102000 "peeps_cars hold on"
	at 116000 "peeps_cars hold off"
	play month "$TESTBASE/standing.sav" "$steps"
	# A month that crashed left no save, and the game would play a new map instead.
	[ -e "$root/month/save/mixed.sav" ] || exit 1
	play load "$root/month/save/mixed.sav" $'peeps_parking spots\npeeps_parking bays'
	python3 tools/cars/park_rows.py "$root"
}

# look <ticks> <name> <town> [review]: the town's council at that tick, reviewed first when asked, under a name.
look() {
	at "$1" "echo mark,$2"
	at "$1" "peeps_council $3${4:+ $4}"
}

# A commute pass ends about once in 1800 ticks, later at a busy hour, so reviews 3700 ticks apart each have one. Town 0 is
# a city of which every item is dropped, so its council asks anew. Town 1 is the same with a parking house from the start.
# Town 2 is lobbied, then gets a house nobody uses. Town 3 is made a city, has too little money for the cars that a test parks there, and stops being one.
play_council() {
	steps="peeps_parking 1 near 1 house 1
peeps_parking city 3 on"
	look 100 old_save 0
	for town in 0 1 2; do at 5000 "peeps_council forget $town"; done
	for review in 1 2 3 4; do
		look $((5000 + review * 3700 - 1)) ask_before_$review 0
		look $((5000 + review * 3700)) ask_$review 0 review
		look $((5000 + review * 3700)) room_$review 1 review
	done
	at 8600 "echo mark,lobby_room"
	at 8600 "peeps_council lobby 1 parking 1"
	at 8600 "echo mark,lobby"
	at 8600 "peeps_council lobby 2 parking 1"
	at 8600 "echo mark,bid"
	at 8600 "peeps_council bid 2 parking 1 1000"
	at 8600 "peeps_council forget 3"
	at 8600 "peeps_council raise 3 parking"
	at 12300 "peeps_council count 3 parked 1 1000000"
	look 12301 poor_before 3
	look 12302 poor 3 review
	at 12303 "peeps_parking city 3 off"
	look 12304 no_city 3 review
	at 12400 "peeps_parking 1 near 2 house 1"
	at 12401 "peeps_council 2 review"
	at 12402 "peeps_council idle 2 parking 10"
	look 16100 idle_11 2 review
	look 19800 idle_12 2 review
	# Its homes keep their cars in the bays, so the second company's lot and the first one's houses both earn.
	at 20000 "peeps_council raise 0 parking"
	look 23700 unmet 0 review
	at 23701 "peeps_parking 1 near 0 house 1"
	at 23701 "peeps_parking 2 near 0 lot 2"
	look 27400 built 0 review
	at 27401 "peeps_parking tall 0 on"
	look 35000 paid_before 0
	look 35001 paid 0 review
	look 35002 no_pass 0 review
	at 35003 "peeps_council idle 0 parking 5"
	for ((review = 1; review <= 14; review++)); do look $((35000 + review * 3500)) month_$review 0 review; done
	look 85000 gone_before 0
	at 85001 "peeps_airport bankrupt 2"
	look 85002 gone 0
	look 85003 gone_paid 0 review
	look 92000 saved 0
	at 92000 "save mixed"
	for ((ticks = 150000; ticks <= 175000; ticks += 500)); do look $ticks hour 0; done
	play council "$TESTBASE/standing.sav" "$steps"
	[ -e "$root/council/save/mixed.sav" ] || return 1
	play council_load "$root/council/save/mixed.sav" $'echo mark,loaded\npeeps_council 0'
	python3 tools/cars/park_council.py "$root"
}

failed=0
for part in stands council; do
	[ "$half" = all ] || [ "$half" = $part ] || continue
	play_$part || failed=1
done
[ ! -e "$root/faults.txt" ] && [ $failed = 0 ]
