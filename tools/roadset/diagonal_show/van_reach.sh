#!/usr/bin/env bash
# Usage: van_reach.sh <work dir> <binary>. Company vans whose stops cannot be reached (docs/peeps-vans.md Cuts) on the
# flat scene map, headless. Each block sends a van: U a stop on a road apart from its depot's, C a stop cut off while
# the van drives on its way, O a stop on a ring a one-way road leads into, R a stop past a gap that month 2 fills, N a
# round of two pick-ups apart, which never leaves its depot, Br a stop over a bridge, and T the town round of vans.sh
# planned after its run's joint to the depot's road is cut. A stop the van cannot reach is skipped ("nopath") and every
# van ends its round within the month, never driving in circles until it gives up. van_reach_check.py names what failed.
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")
X=40
Y=60

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/newgrf" "$W/ai/VanOwner"
copy_grfs "$W"
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cat > "$W/ai/VanOwner/info.nut" <<'NUT'
class VanOwner extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "VanOwner"; }
	function GetShortName()   { return "VOWN"; }
	function GetDescription() { return "Owns the company of the van scene and does nothing"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-11-19"; }
	function CreateInstance() { return "VanOwner"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}
RegisterAI(VanOwner());
NUT
cat > "$W/ai/VanOwner/main.nut" <<'NUT'
class VanOwner extends AIController {
	function Start() { while (true) this.Sleep(1000); }
	function Save() { return {}; }
	function Load(version, data) {}
}
NUT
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
[economy]
day_length_factor = 1
max_town_heightlevel = 2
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

road() { echo "peeps_motorway try stub $1 $2 $3 $4"; }
mw() { echo "peeps_motorway try $*"; }
v() { echo "peeps_van $*"; }
U=$((X + 10))
O=$((X + 30))
R=$((X + 42))
N=$((X + 52))
B=$((X + 62))
scene() {
	# U: a dead-end straight from a depot, and a straight beside it that nothing joins.
	road $U $Y $U $((Y + 8))
	road $((U + 3)) $Y $((U + 3)) $((Y + 8))
	mw roaddepot $U $((Y - 1)) $U $Y
	# C: a long dead-end straight a van starts on, cut in month 2 between the van and its stop.
	road 8 $((Y - 15)) 252 $((Y - 15))
	# O: a two-way straight from a depot, then a one-way stretch down into a ring.
	road $O $Y $O $((Y + 10))
	mw oneway $O $((Y + 5)) $O $((Y + 6))
	road $O $((Y + 7)) $((O + 3)) $((Y + 7))
	road $((O + 3)) $((Y + 7)) $((O + 3)) $((Y + 10))
	road $O $((Y + 10)) $((O + 3)) $((Y + 10))
	mw roaddepot $O $((Y - 1)) $O $Y
	# R: a straight from a depot, a one-tile gap, and a straight past it.
	road $R $Y $R $((Y + 3))
	road $R $((Y + 5)) $R $((Y + 8))
	mw roaddepot $R $((Y - 1)) $R $Y
	# N: a short straight from a depot, and a straight beside it that nothing joins.
	road $N $Y $N $((Y + 3))
	road $((N + 2)) $Y $((N + 2)) $((Y + 6))
	mw roaddepot $N $((Y - 1)) $N $Y
	# Br: a straight from a depot onto a bridge over a cross road, and on past it.
	road $((B - 2)) $((Y + 5)) $((B + 2)) $((Y + 5))
	road $B $Y $B $((Y + 3))
	mw scriptroad $B $((Y + 3))
	mw roadbridge $B $((Y + 4)) $B $((Y + 6))
	road $B $((Y + 7)) $B $((Y + 10))
	mw roaddepot $B $((Y - 1)) $B $Y
	for tile in "$O $((Y + 5))" "$O $((Y + 6))" "$B $((Y + 3))" "$B $((Y + 4))" "$B $((Y + 6))" "$B $((Y + 7))"; do
		echo "peeps_motorway info $tile"
	done
}
# T: vans.sh's town run with its joint to the depot's straight cut, then the round planned: its pick-up beside the
# driver's home lies off the depot's road.
town_round() {
	echo "peeps_diagroad build 244 206 242 207 upper"
	road 244 196 244 205
	echo "peeps_motorway try scriptroad 244 205"
	echo "peeps_motorway try roaddepot 244 195 244 196"
	echo "peeps_diagroad remove 244 206 244 206 upper"
	echo "peeps_van pickup 243,208"
	echo "peeps_van round 244,195 244,196 11:00 1"
	echo "peeps_van rounds"
}
{
	echo "start_ai VanOwner"
	echo "peeps_drivers waive"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"
{
	echo "script m1.txt"
	echo "getdate"
	scene
	echo "peeps_van trace on"
	# C drives a month and more to its stop, so it is on its way when month 2 cuts the road ahead of it.
	v 9,$((Y - 15)) 250,$((Y - 15)) 10,$((Y - 15))
	v $U,$((Y - 1)) $U,$((Y + 3)) $((U + 3)),$((Y + 5)) $U,$((Y + 6))
	v $O,$((Y - 1)) $((O + 3)),$((Y + 8)) $O,$((Y + 2))
	v $R,$((Y - 1)) $R,$((Y + 6)) $R,$((Y + 2))
	v $N,$((Y - 1)) $((N + 2)),$((Y + 2)) $((N + 2)),$((Y + 5)) $((N + 2)),$((Y + 4))
	v $B,$((Y - 1)) $B,$((Y + 9)) $B,$((Y + 2))
	echo "peeps_van list"
	echo "schedule on-next-calendar-month scripts/m2.scr"
} > "$W/scripts/m1.scr"
{
	echo "peeps_van list"
	echo "script"
	echo "script m2.txt"
	echo "getdate"
	echo "peeps_van list"
	echo "peeps_motorway try clear 245 $((Y - 15)) 245 $((Y - 15))"
	road $R $((Y + 3)) $R $((Y + 5))
	v $R,$((Y - 1)) $R,$((Y + 6)) $R,$((Y + 2))
	town_round
	echo "peeps_van list"
	echo "schedule on-next-calendar-month scripts/m3.scr"
} > "$W/scripts/m2.scr"
# Month 3 gives C's van the time to drive home.
echo "schedule on-next-calendar-month scripts/m4.scr" > "$W/scripts/m3.scr"
{
	echo "peeps_van list"
	echo "peeps_van rounds"
	echo "check_caches"
	echo "peeps_check"
	echo "script"
	echo "save reach"
	echo "quit"
} > "$W/scripts/m4.scr"

(cd "$W" && exec timeout 900 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-5}" > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=

python3 "$(dirname "$0")/van_reach_check.py" "$W/m1.txt" "$W/m2.txt" "$X" "$Y"
