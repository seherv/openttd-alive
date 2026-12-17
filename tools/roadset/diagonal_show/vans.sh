#!/usr/bin/env bash
# Usage: vans.sh <work dir> <binary>. Company vans on diagonal pieces (docs/peeps-vans.md, DESIGN.md Diagonal roads
# step 5b) on the flat scene map, headless. The console lays five blocks of straights and pieces: A a two-way lone run
# between straights, B a run ending open, C a pair in a loop, D a one-way run in a loop, E a T where a run ends on a
# straight, F a lone piece off a straight ending open, G a straight with a one-piece run ending open on its side, with
# homes beside A, C and D, and T a run off the town to a depot. Vans from road tiles halt in the middle
# of a run, on the piece bending into a straight, on the last piece before the open end, on a pair and its single
# carriageway piece, and on the one-way run from the wrong way round, each with a stop behind it. A round on T takes a
# town worker from the piece beside home. The run fails unless each home's pick-up is the piece beside it, every van
# halts at each pick-up at the middle of its drive path and ends its round, turns only on two-way runs, never on the
# pair or the one-way run, the round's driver boards on the piece and arrives by its target, and peeps_check passes.
# It saves save/vans.sav.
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
# An AI that only owns the company the console lays the roads and sends the vans for.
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
# A drag's far end keeps only its inward half, so a straight onto a run's end takes its other half from a one tile
# script drag.
whole() { echo "peeps_motorway try scriptroad $1 $2"; }
d() { echo "peeps_diagroad $*"; }
A=$((X + 10))
B=$((X + 20))
C=$((X + 30))
D=$((X + 42))
E=$((X + 52))
F=$((X + 62))
G=$((X + 72))
# Homes on both sides of the lone run, the pair and the one-way run.
HOUSES="$A,$((Y + 7)) $((A - 1)),$((Y + 8)) $((A - 2)),$((Y + 6)) $((A - 3)),$((Y + 7)) $C,$((Y + 8)) $((C - 2)),$((Y + 6))
	$((C - 3)),$((Y + 7)) $D,$((Y + 7)) $((D - 1)),$((Y + 8)) $((D - 2)),$((Y + 6)) $((D - 3)),$((Y + 7))"
scene() {
	# A: a two-way run from a straight down to a straight.
	d build $A $((Y + 6)) $((A - 4)) $((Y + 9)) upper
	road $A $Y $A $((Y + 5))
	whole $A $((Y + 5))
	road $((A - 4)) $((Y + 10)) $((A - 4)) $((Y + 16))
	# B: a run off a straight that ends open.
	d build $B $((Y + 6)) $((B - 2)) $((Y + 7)) upper
	road $B $Y $B $((Y + 5))
	whole $B $((Y + 5))
	# C: a pair, its two carriageways joined in a loop.
	d build $C $((Y + 6)) $((C - 3)) $((Y + 8)) upper
	d build $C $((Y + 6)) $((C - 2)) $((Y + 8)) lower
	road $C $Y $C $((Y + 5))
	whole $C $((Y + 5))
	road $((C - 3)) $((Y + 9)) $((C - 3)) $((Y + 15))
	road $((C + 1)) $((Y + 6)) $((C + 5)) $((Y + 6))
	road $((C - 2)) $((Y + 9)) $((C - 2)) $((Y + 15))
	road $((C - 3)) $((Y + 15)) $((C - 2)) $((Y + 15))
	road $((C + 5)) $Y $((C + 5)) $((Y + 6))
	road $C $Y $((C + 5)) $Y
	# D: a one-way run flowing south, in a loop.
	d oneway $D $((Y + 6)) $((D - 4)) $((Y + 9)) upper
	road $D $Y $D $((Y + 5))
	whole $D $((Y + 5))
	road $((D - 4)) $((Y + 10)) $((D - 4)) $((Y + 15))
	road $((D - 4)) $((Y + 15)) $((D + 3)) $((Y + 15))
	road $((D + 3)) $Y $((D + 3)) $((Y + 15))
	road $D $Y $((D + 3)) $Y
	# E: a straight with a run ending on its side, a T on the junction tile.
	road $E $Y $E $((Y + 12))
	d build $E $((Y + 6)) $((E - 2)) $((Y + 7)) upper
	# F: a lone piece off a straight, open at its far end, so it drives as a run's open end (DESIGN.md Diagonal roads).
	d build $F $((Y + 6)) $F $((Y + 6)) upper
	road $F $Y $F $((Y + 5))
	whole $F $((Y + 5))
	# G: a straight with one piece on a tile, open at its far end: a junction tile's one-piece run.
	road $G $Y $G $((Y + 12))
	d build $G $((Y + 6)) $G $((Y + 6)) upper
	echo "setting economy.place_houses 2"
	for tile in $HOUSES; do
		echo "peeps_motorway try house ${tile/,/ }"
	done
	echo "peeps_motorway try roaddepot $A $((Y - 1)) $A $Y"
	for tile in "$A $((Y + 6))" "$((A - 1)) $((Y + 7))" "$((A - 4)) $((Y + 9))" "$((B - 2)) $((Y + 7))" "$((C - 1)) $((Y + 7))" \
			"$((C - 1)) $((Y + 6))" "$((D - 2)) $((Y + 7))" "$E $((Y + 6))" "$F $((Y + 6))" "$G $((Y + 6))"; do
		d info $tile
	done
	for tile in "$A $Y" "$A $((Y + 5))" "$((A - 4)) $((Y + 10))" "$((A - 4)) $((Y + 16))" "$((C - 3)) $((Y + 15))" "$((C - 2)) $((Y + 15))"; do
		echo "peeps_motorway info $tile"
	done
}
v() { echo "peeps_van $*"; }
# T: a lone run off the north end of the town's street at 242,208, ending on a straight north to a depot. On the
# second month's first morning the town's day worker at 243,208 is home beside its piece 243,207 and the nearest past a
# walk from the straight's top, so a round takes them there: the van comes down the run, halts on the piece and turns.
# The seed fixes the town, but a town growth change can move that home: vans_check.py then names the driver's home.
town_round() {
	d build 244 206 242 207 upper
	road 244 196 244 205
	whole 244 205
	echo "peeps_motorway try roaddepot 244 195 244 196"
	echo "peeps_van pickup 243,208"
	echo "peeps_van round 244,195 244,196 11:00 1"
	echo "peeps_van rounds"
}
pickups() {
	for tile in $HOUSES; do
		echo "peeps_van pickup $tile"
	done
}
vans() {
	# A1 halts mid run, then on the piece bending into the far straight, with its drop-off behind it.
	v $A,$((Y + 1)) $((A - 1)),$((Y + 7)) $((A - 4)),$((Y + 9)) $((A - 2)),$((Y + 7))
	# A2 comes up from the far straight to the piece bending into the near one, its drop-off behind it.
	v $((A - 4)),$((Y + 14)) $A,$((Y + 6)) $((A - 1)),$((Y + 6))
	# B1 halts on the last piece before the open end.
	v $B,$((Y + 1)) $((B - 2)),$((Y + 7)) $B,$((Y + 3))
	# C1 and C2 halt on a pair tile, each with its drop-off behind on one way round.
	v $((C + 5)),$((Y + 3)) $((C - 1)),$((Y + 7)) $((C + 2)),$((Y + 6))
	v $((C + 5)),$((Y + 1)) $((C - 1)),$((Y + 7)) $C,$((Y + 3))
	# C3 halts on a carriageway's single piece.
	v $((C - 2)),$((Y + 12)) $((C - 1)),$((Y + 6)) $((C - 2)),$((Y + 13))
	# D1 starts south of the one-way run, the wrong way round. D2 has its drop-off behind it on the run.
	v $((D - 4)),$((Y + 12)) $((D - 2)),$((Y + 7)) $((D - 4)),$((Y + 13))
	v $((D + 3)),$((Y + 8)) $((D - 2)),$((Y + 8)) $((D - 1)),$((Y + 6))
	# E1 passes the T both ways to stops on its run and on the straight.
	v $E,$((Y + 1)) $((E - 2)),$((Y + 7)) $E,$((Y + 10)) $((E - 1)),$((Y + 6))
	# F1 halts on the lone piece and turns at its open end.
	v $F,$((Y + 1)) $F,$((Y + 6)) $F,$((Y + 3))
	# G1 passes the junction tile both ways.
	v $G,$((Y + 1)) $G,$((Y + 10)) $G,$((Y + 3))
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
	pickups
	echo "peeps_van trace on"
	vans
	echo "peeps_van list"
	echo "schedule on-next-calendar-month scripts/m2.scr"
} > "$W/scripts/m1.scr"
{
	echo "peeps_van list"
	echo "script"
	echo "script m2.txt"
	echo "getdate"
	town_round
	vans
	echo "peeps_van list"
	echo "schedule on-next-calendar-month scripts/m3.scr"
} > "$W/scripts/m2.scr"
{
	echo "peeps_van list"
	echo "check_caches"
	echo "peeps_check"
	echo "script"
	echo "save vans"
	echo "quit"
} > "$W/scripts/m3.scr"

(cd "$W" && exec timeout 900 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-5}" > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=

python3 "$(dirname "$0")/vans_check.py" "$W/m1.txt" "$W/m2.txt" "$A" "$B" "$C" "$D" "$Y" "$F"
