#!/usr/bin/env bash
# Usage: run.sh <work dir> <binary>. Lays the long peel test scene headless on the flat 256x256 scene map
# (testlib.sh scene_map) and saves save/peel.sav for ui_shot.sh. On each axis the console levels an area and lays a
# straight motorway pair, A the way the axis runs and B back, with two diamonds over it. The road diamond has ramps
# whose road slips turn alongside and run on for 4 tiles, laid by player drags that set them one-way with the flow,
# two ramp first and two from the crossing road in. The motorway diamond's slips split off and merge in, turning
# alongside the same way, A's laid bend first and B's split or merge first. Between them stand the controls, which
# draw as before: a two-way road slip a script laid, one made one-way against the flow, and one only 3 tiles
# alongside. Prints the motorway lines and fails when a drag is refused, a join peels against the rule or the wrong
# way, or a slip's one-way is not what the drags should leave.
# Before the save, the PeelShow AI runs buses round both diamonds along X for a month.
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai"
copy_grfs "$W"
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/PeelShow" "$W/ai/"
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
[difficulty]
number_towns = 4
industry_density = 0
max_no_competitors = 0
infinite_money = true
[construction]
max_bridge_length = 3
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
# Roads are under test: `peeps_drivers waive` lets vehicles leave without drivers, as a depot can have no home in reach.
printf 'peeps_drivers waive\nstart_ai PeelShow\nschedule on-next-calendar-month scripts/m1.scr\n' > "$W/scripts/game_start.scr"

# The scene is written along the pair: d tiles on from its start, a tiles across from A, with A's kerb at a = -1 and
# B's at a = 2. Along X, A runs +x on row Y. Along Y, A runs +y on column X + 1, so its kerb is the column east of it.
X=${SCENE_X:-40}
Y=${SCENE_Y:-40}
printf 'SCENE_X <- %d;\nSCENE_Y <- %d;\n' "$X" "$Y" > "$W/ai/PeelShow/scene.nut"
axis=x
at() {
	if [ "$axis" = x ]; then echo "$((X + $1)) $((Y + $2))"; else echo "$((X + 1 - $2)) $((Y + $1))"; fi
}
mway() { echo "peeps_motorway $(at "$1" "$2") $(at "$3" "$4")"; }
try() { echo "peeps_motorway try $1 $(at "$2" "$3") $(at "$4" "$5")"; }
info() { echo "peeps_motorway info $(at "$1" "$2")"; }
# A road slip off a ramp at d = $1 on the kerb row a = $2, alongside for $3 tiles toward $4 (+1 or -1), then 3 tiles
# away from the motorway toward $5, and on to the crossing road at d = $6 unless it is "-". $7 lays it: road, ramp first,
# roadin, the same drags from the crossing road in with the ramp last, or scriptroad.
road_slip() {
	local d=$1 a=$2 alongside=$3 out=$4 away=$5 cross=$6 tool=$7
	local turn=$((d + out * alongside)) end=$((a + away * 3))
	local drags=("$d $a $d $((a + (a < 0 ? 1 : -1)))" "$d $a $turn $a" "$turn $a $turn $end")
	[ "$cross" = - ] || drags+=("$turn $end $cross $end")
	local i
	if [ "$tool" = roadin ]; then
		for ((i = ${#drags[@]} - 1; i >= 0; i--)); do try road ${drags[i]}; done
	else
		for ((i = 0; i < ${#drags[@]}; i++)); do try "$tool" ${drags[i]}; done
	fi
}
# One-way over a slip's straights from d = $1 to $2 on row a = $3, dragged the way $4 flows.
slip_oneway() {
	local first=$1 last=$2 a=$3 flow=$4
	if [ $(((last - first) * flow)) -lt 0 ]; then try oneway "$last" "$a" "$first" "$a"; else try oneway "$first" "$a" "$last" "$a"; fi
}
# Expects the join at d = $1, a = $2 to peel toward $3 (+1 or -1) along the pair, or not at all for "none".
expect_peel() {
	local out=$3
	if [ "$out" != none ]; then
		if [ "$axis" = x ]; then out=$((out > 0 ? 2 : 0)); else out=$((out > 0 ? 1 : 3)); fi
	fi
	echo "peel $(at "$1" "$2") $out" >> "$W/expect.txt"
	info "$1" "$2"
}
# Expects the slip tile at d = $1, a = $2 to be one-way, or two-way for "twoway".
expect_way() {
	echo "way $(at "$1" "$2") $3" >> "$W/expect.txt"
	info "$1" "$2"
}
scene() {
	try level -10 -10 80 11
	mway 0 0 78 0
	mway 78 1 0 1
	# The road diamond, its crossing road bridged over both carriageways at d = 16: exits peel downstream, entries
	# upstream, and every slip flows the way its carriageway does.
	try road 16 -8 16 9
	road_slip 8 -1 5 1 -1 16 road
	road_slip 24 -1 5 -1 -1 16 roadin
	road_slip 24 2 5 -1 1 16 road
	road_slip 8 2 5 1 1 16 roadin
	# The controls: a two-way slip, one made one-way against B's flow, and one that turns away after 3 tiles alongside.
	# The first two are a script's drags, which set no one-way.
	road_slip 32 -1 5 1 -1 - scriptroad
	road_slip 40 2 5 -1 1 - scriptroad
	slip_oneway 39 36 2 1
	road_slip 44 -1 3 1 -1 - road
	slip_oneway 45 46 -1 1
	# The motorway diamond at d = 62, each slip turning alongside for 5 tiles and then away. B's joins sit a tile on from
	# A's. A's slips are laid bend first, B's split or merge first.
	try road 62 -8 62 9
	mway 54 -1 59 -1
	mway 59 -1 59 -5
	mway 54 0 54 -1
	mway 65 -5 65 -1
	mway 65 -1 70 -1
	mway 70 -1 70 0
	mway 71 1 71 2
	mway 71 2 66 2
	mway 66 2 66 6
	mway 53 2 53 1
	mway 58 2 53 2
	mway 58 6 58 2
	# The split's slip and the merge's joined on to the crossing road, so the AI's buses run round both diamonds.
	try road 59 -6 59 -8
	try road 59 -8 62 -8
	try road 58 7 58 9
	try road 58 9 62 9
	expect_peel 8 0 1
	expect_peel 24 0 -1
	expect_peel 24 1 -1
	expect_peel 8 1 1
	expect_peel 54 0 1
	expect_peel 70 0 -1
	expect_peel 71 1 -1
	expect_peel 53 1 1
	local control
	for control in "32 0" "40 1" "44 0"; do
		expect_peel $control none
	done
	# Each road slip's first straight and its last before the crossing road, which the drags set one-way.
	local slip
	for slip in "9 -1" "15 -4" "23 -1" "17 -4" "23 2" "17 5" "9 2" "15 5"; do
		expect_way $slip oneway
	done
	# The controls are what they claim: the script's slip two-way, the others one-way.
	expect_way 33 -1 twoway
	expect_way 38 2 oneway
	expect_way 45 -1 oneway
}
# The same scene along X near the top of the map and along Y beside it.
: > "$W/expect.txt"
{
	echo "script m1.txt"
	scene
	X=40 Y=110 axis=y scene
	echo "script"
	echo "schedule on-next-calendar-month scripts/m2.scr"
} > "$W/scripts/m1.scr"
# A month on, PeelShow's buses run round both diamonds on the X scene.
printf 'save peel\nquit\n' > "$W/scripts/m2.scr"

(cd "$W" && exec timeout 600 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-5}" > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=
grep -h "^motorway," "$W/m1.txt" || true
[ -f "$W/save/peel.sav" ] || { echo "peel: no save"; exit 1; }
failed=0
! grep "^motorway," "$W/m1.txt" | grep -v ",level," | grep -q "refused" || { echo "peel: FAIL a refused drag"; failed=1; }
grep "^motorway,try,level," "$W/m1.txt" | grep -v "already flat" | grep -q "refused" && echo "peel: a level drag was refused, check the area"
# Each diamond's 4 joins peel the way their slips run, on both axes. No control peels. Each slip's one-way is as expected.
while read -r check x y want; do
	line=$(grep -m1 "^motorway,info,$x,$y," "$W/m1.txt" || true)
	[ -n "$line" ] || { echo "peel: FAIL no info line for $x,$y"; failed=1; continue; }
	if [ "$check" = peel ]; then
		got=$(sed -n 's/.*,peel,\([^,]*\),.*/\1/p' <<< "$line")
	else
		got=$(sed -n 's/.*,drd,\([0-9]*\),.*/\1/p' <<< "$line")
		[ "$got" = 0 ] && got=twoway || got=oneway
	fi
	[ "$got" = "$want" ] || { echo "peel: FAIL $check at $x,$y is $got, not $want"; failed=1; }
done < "$W/expect.txt"
[ "$failed" -eq 0 ] && echo "peel: all checks ok"
exit "$failed"
