#!/usr/bin/env bash
# Usage: bends.sh <work dir> <binary>. Lays the diagonal road join scene headless on the flat 256x256 scene map
# (testlib.sh scene_map) and saves save/bends.sav for ui_shot.sh, which shoots it paused (UI_SHOT_START "pause"), since
# the tile loop takes each roadside back toward its town zone's. Each roadside gets one block of every join kind: grass,
# paved with street lights, trees, snow and barren (BLOCKS). Each block holds the spread into a straight for each track
# at each end (runs A to D), the four V corners, the run end at a junction, a slope, road works, a zebra, a Street run
# on Road, tram, a lone piece across a run's end, a lone pair, a pair spreading into two straights, a one-tile straight
# between two runs, a one-way straight, two open ends, an end with a crossroads across it, and ends across a level
# crossing and a drive-through stop, and a one-tile stub open past its square end. Prints every `ends` line to m1.txt
# and fails when a case's ends differ from what
# the scene expects. The BendsIdle AI owns the company the console builds as.
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai"
copy_grfs "$W"
cp -r "$(dirname "$0")/BendsIdle" "$W/ai/"
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
scene_map "$W/scene_map.png"
cat > "$W/test.cfg" <<CFG
[game_creation]
map_x = 8
map_y = 8
landscape = temperate
starting_year = 2020
amount_of_rivers = 0
heightmap_height = 15
custom_town_number = 1
tree_placer = 0
[difficulty]
number_towns = 4
industry_density = 0
max_no_competitors = 0
infinite_money = true
[construction]
terraform_frame_burst = 32768
[economy]
max_town_heightlevel = 2
[vehicle]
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
printf 'start_ai BendsIdle\nschedule on-next-calendar-month scripts/m1.scr\n' > "$W/scripts/game_start.scr"

# Each block's north tile and roadside, 40 tiles apart, clear of the scene map's town pocket.
BLOCKS=("40 40 grass" "90 40 lights" "140 40 trees" "40 90 grass snow" "90 90 barren")
BX=0
BY=0
d() { echo "peeps_diagroad $*"; }
# A tile of the block, relative to its north tile.
at() { echo "$((BX + $1)) $((BY + $2))"; }
run() { d build "$(at "$1" "$2")" "$(at "$3" "$4")" "${@:5}"; }
road() { echo "peeps_motorway try ${3:-road} $(at "$1" "$2") $(at "$4" "$5")"; }
drag() { echo "peeps_motorway try $1 $(at "$2" "$3") $(at "$4" "$5")"; }
raise() { d raise "$(at "$1" "$2")" "$3"; }
ends() { echo "peeps_diagroad ends $(at "$1" "$2")"; }
expect() { echo "$(at "$1" "$2") $3" >> "$W/expect.txt"; ends "$1" "$2"; }

block() {
	# Runs A and B across the screen, C and D up it, each spreading into a straight at both ends. A starts upper, B
	# lower, C left and D right, so every track spreads at its first edge and at its second.
	run 4 6 5 4 upper
	drag road 4 6 1 6
	drag road 5 4 8 4
	expect 4 6 "track,2,ends,straight,run_on"
	expect 5 4 "track,3,ends,run_on,straight"
	run 4 12 6 11 lower
	drag road 4 12 4 15
	drag road 6 11 6 8
	expect 4 12 "track,3,ends,straight,run_on"
	expect 6 11 "track,2,ends,run_on,straight"
	run 12 4 14 5 left
	drag road 12 4 12 1
	drag road 14 5 14 8
	expect 12 4 "track,4,ends,run_on,straight"
	expect 14 5 "track,5,ends,run_on,straight"
	run 12 12 13 14 right
	drag road 12 12 9 12
	drag road 13 14 16 14
	expect 12 12 "track,5,ends,straight,run_on"
	expect 13 14 "track,4,ends,straight,run_on"
	# The V corners: across an X edge upper with left and right with lower, across a Y edge upper with right and left
	# with lower.
	run 22 6 23 5 upper
	run 21 6 20 5 left
	expect 22 6 "track,2,ends,v,run_on"
	run 22 12 23 13 right
	run 21 12 20 13 lower
	expect 22 12 "track,5,ends,v,run_on"
	run 30 6 29 7 upper
	run 30 5 29 4 right
	expect 30 6 "track,2,ends,run_on,v"
	run 30 13 31 14 left
	run 30 12 31 11 lower
	expect 30 13 "track,4,ends,run_on,v"
	# Run A's shape into a straight that cannot take half: a T junction, a slope, road works, tram. A zebra's straight
	# takes half as a plain one does, and so does a Road straight beyond a Street run, since the two draw alike.
	run 4 22 5 20 upper
	drag road 4 22 1 22
	drag road 3 22 3 24
	expect 4 22 "track,2,ends,taper,run_on"
	raise 9 22 n
	raise 9 22 e
	run 10 22 11 20 upper
	drag road 10 22 7 22
	expect 10 22 "track,2,ends,taper,run_on"
	run 16 22 17 20 upper
	drag road 16 22 13 22
	run 22 22 23 20 upper
	drag road 22 22 19 22
	drag lights 21 22 21 22
	expect 22 22 "track,2,ends,straight,run_on"
	run 28 22 29 20 upper street
	drag road 28 22 25 22
	expect 28 22 "track,2,ends,straight,run_on"
	run 34 22 35 20 upper
	drag road 34 22 31 22
	drag tram 33 22 31 22
	expect 34 22 "track,2,ends,taper,run_on"
	# A lone piece across a run's end, a lone pair, a pair whose pieces both spread, a one-tile straight between two
	# runs, and a run into a one-way straight.
	run 10 30 11 28 upper
	run 9 30 9 30 right
	expect 10 30 "track,2,ends,open,run_on"
	run 16 30 16 30 upper
	run 16 30 16 30 lower
	run 22 30 23 28 upper
	run 22 30 24 29 lower
	drag road 22 30 19 30
	drag road 22 30 22 33
	expect 22 30 "track,2,ends,straight,run_on,drive,2,0,track,3,ends,straight,run_on,drive,2,0"
	run 28 32 29 30 upper
	run 31 30 32 28 upper
	drag road 29 30 31 30
	expect 30 30 "bend,0,3,bend,2,2"
	run 4 30 5 28 upper
	drag road 4 30 1 30
	drag oneway 3 30 1 30
	expect 4 30 "track,2,ends,straight,run_on"
	# Runs ending open: on a slope, the last tile's north corner up so its lower piece lies level, and beside a straight
	# along the end's edge, which meets no end.
	raise 35 28 n
	run 34 30 35 28 upper
	expect 35 28 "track,3,ends,run_on,open,drive,0,5"
	run 34 36 35 34 upper
	drag road 36 33 36 35
	expect 35 34 "track,3,ends,run_on,open,drive,0,5"
	# The same end with a crossroads across its edge, whose road meets it: it draws square to the edge and drives on.
	run 28 36 29 34 upper
	drag road 30 34 31 34
	drag road 30 33 30 35
	expect 29 34 "track,3,ends,run_on,taper,drive,0,4"
	# Square ends across a level crossing and a drive-through stop, where no taper scene draws, so the kerb stays eased.
	run 4 37 5 35 upper
	drag road 4 37 1 37
	drag rail 3 37 3 37
	expect 4 37 "track,2,ends,taper,run_on"
	run 10 37 11 35 upper
	drag road 10 37 7 37
	drag stop 9 37 9 37
	expect 10 37 "track,2,ends,taper,run_on"
	# A one-tile stub, square onto a T and open at its far end, whose taper takes the open far end's row.
	run 16 37 16 37 upper
	drag road 16 37 13 37
	drag road 15 37 15 35
	expect 16 37 "track,2,ends,taper,open"
}

{
	echo "script m1.txt"
	for spec in "${BLOCKS[@]}"; do
		read -r BX BY look snow <<< "$spec"
		block
		d look "$(at 0 0)" "$(at 38 38)" "$look" ${snow:-}
		# Road works after the roadside, which ends them, so their fallback is read after.
		d look "$(at 13 22)" "$(at 15 22)" "$look" ${snow:-} works
		expect 16 22 "track,2,ends,taper,run_on"
	done
	echo "script"
	printf 'save bends\nquit\n'
} > "$W/scripts/m1.scr"

(cd "$W" && exec timeout 600 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-5}" > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=
[ -f "$W/save/bends.sav" ] || { echo "bends: no save"; exit 1; }
failed=0
while read -r x y want; do
	line=$(grep "^diagroad,ends,$x,$y," "$W/m1.txt" | head -1)
	[[ "$line" == *"$want"* ]] || { echo "bends: FAIL $x $y wants $want, got ${line:-nothing}"; failed=1; }
done < "$W/expect.txt"
# Every build must stand, or a case beside a crossing or a stop proves nothing.
if grep -q "refused" "$W/m1.txt"; then
	grep -h "refused" "$W/m1.txt" | sed 's/^/bends: FAIL /'
	failed=1
fi
[ "$failed" -eq 0 ] && echo "bends: ends ok, save/bends.sav"
exit "$failed"
