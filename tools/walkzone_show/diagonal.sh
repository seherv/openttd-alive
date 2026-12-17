#!/usr/bin/env bash
# Usage: diagonal.sh <work dir> <binary>. Walk zones on diagonal road pieces (DESIGN.md Diagonal roads, step 5c) on the
# flat scene map, headless: a paved and a country lone run, a pair, a run bending into a straight, a side street T onto
# a run, a straight crossing a run, two runs crossing, a T whose run arm leads to a motorway, two Ts one tile apart and
# a T with slopes beside, each with a bus stop and houses on both sides (diagonal_scene.py). Month 1 lays them, prints
# how the walk graph reads the junction and piece tiles, each zone, each house's walk and each junction's crosswalks,
# then lays a paved run through the paved block's zone and takes it up, lays a stem off that run and takes it up, snows
# on the T, and puts a road bridge head on the tile past a bend whose road runs on under the first span to a junction,
# then lays the motorway there again. Pave lasts only until a road's tile loop, so all of it runs in one tick. The run
# fails unless each house is in or out of its zone as wanted, each junction's crosswalks are as wanted with no map
# fault, snow takes them, the zone follows each change, every saved zone matches a fresh flood, and peeps_check and
# check_caches are clean. It lays a paved run beside the town centre and saves save/diagonal.sav for diagonal_shot.sh.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")
X=40
Y=60

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/newgrf" "$W/ai/WalkOwner"
copy_grfs "$W"
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
# An AI that only owns the company the console lays the roads for.
cat > "$W/ai/WalkOwner/info.nut" <<'NUT'
class WalkOwner extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "WalkOwner"; }
	function GetShortName()   { return "WOWN"; }
	function GetDescription() { return "Owns the company of the diagonal walk scene and does nothing"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-11-20"; }
	function CreateInstance() { return "WalkOwner"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}
RegisterAI(WalkOwner());
NUT
cat > "$W/ai/WalkOwner/main.nut" <<'NUT'
class WalkOwner extends AIController {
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
{
	echo "start_ai WalkOwner"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"
{
	echo "script m1.txt"
	echo "getdate"
	python3 "$here/diagonal_scene.py" lines build $X $Y
	python3 "$here/diagonal_scene.py" lines info $X $Y
	python3 "$here/diagonal_scene.py" lines change $X $Y
	echo "script"
	echo "schedule on-next-calendar-month scripts/m3.scr"
} > "$W/scripts/m1.scr"
{
	echo "script m3.txt"
	echo "getdate"
	echo "peeps_walkzone stale"
	echo "check_caches"
	echo "peeps_check"
	python3 "$here/diagonal_scene.py" lines town $X $Y
	echo "script"
	echo "save diagonal"
	echo "quit"
} > "$W/scripts/m3.scr"

(cd "$W" && exec timeout 600 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-5}" > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=

failed=0
grep -h "refused" "$W/m1.txt" | sed 's/^/diagonal: /' | head -20 || true
python3 "$here/diagonal_scene.py" check $X $Y "$W/m1.txt" "$W/m3.txt" || failed=1
grep -q "^Peep homes ok" "$W/m3.txt" || { echo "diagonal: FAIL peeps_check"; failed=1; }
! grep -qi "cache\|desync\|mismatch" "$W/m3.txt" || { echo "diagonal: FAIL check_caches"; failed=1; }
[ "$failed" -eq 0 ] && echo "diagonal: all checks ok"
exit "$failed"
