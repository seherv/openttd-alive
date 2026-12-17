#!/usr/bin/env bash
# Usage: run.sh <work dir> <binary>. Plays the flat 256x256 scene map (testlib.sh scene_map) headless for 4 months, on
# the original road vehicle acceleration the user plays with. The console lays a straight motorway pair, A running +x
# on row Y and B -x on row Y + 1, from X to X + 64, diamond 2's slips as motorway sides off splits and into merges,
# and each diamond's crossing road as one road drag, which bridges both carriageways. Between the diamonds it runs
# drags chosen to break that bridge: over a single carriageway, one-way, over sides parted by a tile, onto the
# motorway, too long, and onto a junction or a house, and one-way drags over a ramp. DiamondShow joins loops of road
# at both ends and builds the rest of two diamond interchanges, an exit before each crossing road and an entry after
# it on each side. Diamond 1 at X + 20 has slips of road dragged up to the kerb, which makes ramps, and made one-way.
# Diamond 2 at X + 44 has 2 tiles of motorway a slip, joined to the crossing road by two-way road. Buses run end to
# end through both and from each end to a stop on each crossing road. West of diamond 1 and east of diamond 2 the
# console lays junctions whose arms lead to ramps, for their crosswalks. Prints the motorway, walk zone and
# DiamondShow lines, saves save/diamond.sav. SCENE_X=-1 only finds a clear area on the map and prints it.
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")
# Clear of the town's corner of the scene map.
X=${SCENE_X:-16}
Y=${SCENE_Y:-116}

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf"
for grf in "$ROOT/industryset/build/peeps_industries.grf" "$ROOT/vehicleset/build/peeps_road_vehicles.grf" "$ROOT/roadset/build/peeps_roads.grf"; do
	cp "$grf" "$W/newgrf/"
done
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/DiamondShow" "$W/ai/"
printf 'SCENE_X <- %d;\nSCENE_Y <- %d;\n' "$X" "$Y" > "$W/ai/DiamondShow/scene.nut"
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
competitor_speed = 4
infinite_money = true
[economy]
max_town_heightlevel = 2
day_length_factor = 1
place_houses = 1
[construction]
max_bridge_length = 3
[vehicle]
never_expire_vehicles = true
road_side = right
roadveh_acceleration_model = 0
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
	echo "start_ai DiamondShow"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"

# Each side laid by hand, the way it runs, then diamond 2's slips: A's exit splits off at X + 39 and its entry merges at
# X + 49, B's exit splits off at X + 49 and its entry merges at X + 39, each running 2 tiles off the kerb. Then each
# crossing road as one drag: diamond 1's as a player who never picked a bridge type, diamond 2's after the player picked
# the suspension bridge, which cannot span 2 tiles. Both fall back to the beam, the plain bridge of a short span.
D1=$((X + 20))
D2=$((X + 44))
scene="peeps_motorway $X $Y $((X + 64)) $Y
peeps_motorway $((X + 64)) $((Y + 1)) $X $((Y + 1))
peeps_motorway $((X + 39)) $Y $((X + 39)) $((Y - 2))
peeps_motorway $((X + 49)) $((Y - 2)) $((X + 49)) $Y
peeps_motorway $((X + 49)) $((Y + 1)) $((X + 49)) $((Y + 3))
peeps_motorway $((X + 39)) $((Y + 3)) $((X + 39)) $((Y + 1))
peeps_motorway try roadcost $D1 $((Y - 9)) $D1 $((Y + 10))
peeps_motorway try road $D2 $((Y - 10)) $D2 $((Y + 11)) 3"
# Break tests between the diamonds, with bridges at most 3 long. North: a single carriageway at X + 28 crossed by a road
# drag twice and a one-way drag, a ramp off it made one-way with and without its slip, 4 sides side by side crossed by a
# drag too long to bridge, and a drag that ends on carriageway B. South: a single carriageway at X + 28 crossed onto a
# junction and onto a house, and sides at X + 33 and X + 35 parted by a tile, crossed by one bridge.
breaks="peeps_motorway $((X + 28)) $((Y - 11)) $((X + 28)) $((Y - 4))
peeps_motorway try road $((X + 26)) $((Y - 9)) $((X + 30)) $((Y - 9))
peeps_motorway try road $((X + 26)) $((Y - 9)) $((X + 30)) $((Y - 9))
peeps_motorway try oneway $((X + 26)) $((Y - 8)) $((X + 30)) $((Y - 8))
peeps_motorway try road $((X + 31)) $((Y - 6)) $((X + 28)) $((Y - 6))
peeps_motorway try oneway $((X + 28)) $((Y - 6)) $((X + 30)) $((Y - 6))
peeps_motorway try oneway $((X + 28)) $((Y - 6)) $((X + 28)) $((Y - 6))
peeps_motorway $((X + 33)) $((Y - 11)) $((X + 33)) $((Y - 4))
peeps_motorway $((X + 34)) $((Y - 4)) $((X + 34)) $((Y - 11))
peeps_motorway $((X + 35)) $((Y - 11)) $((X + 35)) $((Y - 4))
peeps_motorway $((X + 36)) $((Y - 4)) $((X + 36)) $((Y - 11))
peeps_motorway try road $((X + 31)) $((Y - 9)) $((X + 38)) $((Y - 9))
peeps_motorway try road $((X + 31)) $((Y - 3)) $((X + 31)) $((Y + 1))
peeps_motorway $((X + 28)) $((Y + 12)) $((X + 28)) $((Y + 4))
peeps_motorway try road $((X + 27)) $((Y + 6)) $((X + 27)) $((Y + 8))
peeps_motorway try road $((X + 25)) $((Y + 7)) $((X + 27)) $((Y + 7))
peeps_motorway try road $((X + 26)) $((Y + 7)) $((X + 30)) $((Y + 7))
peeps_motorway try house $((X + 29)) $((Y + 10))
peeps_motorway try road $((X + 26)) $((Y + 10)) $((X + 31)) $((Y + 10))
peeps_motorway $((X + 33)) $((Y + 12)) $((X + 33)) $((Y + 4))
peeps_motorway $((X + 35)) $((Y + 4)) $((X + 35)) $((Y + 12))
peeps_motorway try road $((X + 31)) $((Y + 8)) $((X + 37)) $((Y + 8))"
for tile in "$((X + 28)) $((Y - 6))" "$((X + 29)) $((Y - 6))" "$((X + 30)) $((Y - 6))" "$((X + 27)) $((Y - 8))" "$((X + 29)) $((Y - 8))" "$((X + 30)) $((Y - 8))"; do
	breaks+=$'\n'"peeps_motorway info $tile"
done
# Junctions whose arms lead to a ramp, west of diamond 1, with ramps 4 apart at the closest (user, 2026-10-29: "we dont
# need crosswalks on motorway arms"). North: a T whose west arm reaches a ramp on A at 16 tiles, the bound. South: a T
# whose west arm reaches a ramp on B at 17 tiles, one past the bound, a T between two ramps' roads, and a T whose north
# arm crosses a bridge and hairpins to a ramp on A at 11 tiles. East of diamond 2, a T beside a bus stop whose east arm runs 13
# tiles to a dead end beside A, where m2 builds and removes a ramp.
xwalks="peeps_motorway try road $((X + 2)) $((Y - 10)) $((X + 2)) $Y
peeps_motorway try road $((X + 2)) $((Y - 10)) $((X + 10)) $((Y - 10))
peeps_motorway try road $((X + 8)) $((Y - 11)) $((X + 8)) $((Y - 10))
peeps_motorway try road $((X + 3)) $((Y + 11)) $((X + 3)) $((Y + 1))
peeps_motorway try road $((X + 3)) $((Y + 11)) $((X + 12)) $((Y + 11))
peeps_motorway try road $((X + 10)) $((Y + 12)) $((X + 10)) $((Y + 11))
peeps_motorway try road $((X + 7)) $((Y + 4)) $((X + 7)) $((Y + 1))
peeps_motorway try road $((X + 11)) $((Y + 4)) $((X + 11)) $((Y + 1))
peeps_motorway try road $((X + 7)) $((Y + 4)) $((X + 11)) $((Y + 4))
peeps_motorway try road $((X + 9)) $((Y + 6)) $((X + 9)) $((Y + 4))
peeps_motorway try road $((X + 12)) $((Y - 3)) $((X + 12)) $Y
peeps_motorway try road $((X + 12)) $((Y - 3)) $((X + 14)) $((Y - 3))
peeps_motorway try road $((X + 14)) $((Y - 3)) $((X + 14)) $((Y + 7))
peeps_motorway try road $((X + 13)) $((Y + 5)) $((X + 14)) $((Y + 5))
peeps_motorway try road $((X + 52)) $((Y - 10)) $((X + 52)) $((Y - 6))
peeps_motorway try road $((X + 51)) $((Y - 6)) $((X + 60)) $((Y - 6))
peeps_motorway try road $((X + 60)) $((Y - 6)) $((X + 60)) $((Y - 1))
peeps_motorway try stop $((X + 52)) $((Y - 8))"
# Once the AI joins its roads: each junction tile and the slip tile beside it, then check_caches and peeps_check.
checks=""
for tile in "$((X + 16)) $Y" "$((X + 16)) $((Y - 1))" "$((X + 24)) $Y" "$((X + 24)) $((Y - 1))" \
		"$((X + 24)) $((Y + 1))" "$((X + 24)) $((Y + 2))" "$((X + 16)) $((Y + 1))" "$((X + 16)) $((Y + 2))" \
		"$((X + 39)) $Y" "$((X + 39)) $((Y - 1))" "$((X + 49)) $Y" "$((X + 49)) $((Y - 1))" \
		"$((X + 49)) $((Y + 1))" "$((X + 49)) $((Y + 2))" "$((X + 39)) $((Y + 1))" "$((X + 39)) $((Y + 2))"; do
	checks+="peeps_motorway info $tile"$'\n'
done
# Each diamond's slip junctions, then the junctions west of diamond 1. Then the T east of diamond 2, paved so walk zones
# read its crosswalks, and the bus stop's zone at two tiles across its east arm: before its ramp is built, while the
# ramp stands and after it is removed. The ramp stands outside the stop's zone, so only the mark on the T can flood the zone again. The stop is
# station 0, since DiamondShow builds its own stops once m1 laid the motorway.
for tile in "$D1 $((Y - 3))" "$D1 $((Y + 4))" "$D2 $((Y - 5))" "$D2 $((Y + 6))" "$((X + 8)) $((Y - 10))" \
		"$((X + 3)) $((Y + 1))" "$((X + 10)) $((Y + 11))" "$((X + 9)) $((Y + 4))" "$((X + 14)) $((Y + 5))"; do
	checks+="peeps_motorway info $tile"$'\n'
done
dynamic="peeps_motorway info $((X + 52)) $((Y - 6))
peeps_walkzone at 0 $((X + 53)) $((Y - 5))
peeps_walkzone at 0 $((X + 54)) $((Y - 4))
peeps_walkzone stale"
checks+="peeps_motorway try pave $((X + 51)) $((Y - 10)) $((X + 60)) $((Y - 1))"$'\n'"$dynamic"$'\n'
checks+="peeps_motorway try road $((X + 60)) $((Y - 1)) $((X + 60)) $Y"$'\n'"$dynamic"$'\n'
checks+="peeps_motorway try roadremove $((X + 60)) $((Y - 1)) $((X + 60)) $Y"$'\n'"$dynamic"$'\n'
checks+="check_caches"$'\n'"peeps_check"
month_lines=("" "$scene"$'\n'"$breaks"$'\n'"$xwalks" "$checks" "" "")
for i in 1 2 3 4; do
	{
		echo "script m$i.txt"
		echo "getdate"
		[ -z "${month_lines[$i]}" ] || printf '%s\n' "${month_lines[$i]}"
		echo "script"
		if [ "$i" -lt 4 ]; then echo "schedule on-next-calendar-month scripts/m$((i + 1)).scr"; else printf 'save diamond\nquit\n'; fi
	} > "$W/scripts/m$i.scr"
done

(cd "$W" && exec timeout 900 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-5}" -d script=5 > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=
grep -h "DIAM" "$W/run.log" | grep -v "DIAM speed" | sed 's/.*DIAM /diamond: /'
cat "$W"/m*.txt 2>/dev/null | grep -h "^motorway,\|^walkat,\|^walkstale,stations\|cache\|^Peep homes\|desync\|mismatch" || true
[ "$X" -ge 0 ] || exit 0
[ -f "$W/save/diamond.sav" ] || { echo "diamond: no end save"; exit 1; }
# Fail on a refused build, a drag whose bridge or refusal is not the expected one, a wrong-way or stuck bus, an exit or
# entry no bus used, an AI that stopped reporting, or a failed check.
failed=0
expect() {
	grep -q "^motorway,$1" "$W/m1.txt" || { echo "diamond: FAIL $2"; failed=1; }
}
expect "try,roadcost,$D1,$((Y - 9)),$D1,$((Y + 10)),ok" "diamond 1 crossing drag"
expect "try,road,$D2,$((Y - 10)),$D2,$((Y + 11)),ok" "diamond 2 crossing drag"
expect "try,road,$((X + 26)),$((Y - 9)),$((X + 30)),$((Y - 9)),ok" "drag over a single carriageway"
expect "try,road,$((X + 26)),$((Y - 9)),$((X + 30)),$((Y - 9)),refused,.*already built" "drag over a standing bridge not already built"
expect "try,oneway,$((X + 26)),$((Y - 8)),$((X + 30)),$((Y - 8)),ok" "one-way drag over a single carriageway"
expect "try,oneway,$((X + 28)),$((Y - 6)),$((X + 30)),$((Y - 6)),ok" "one-way drag over a ramp and its slip"
expect "try,oneway,$((X + 28)),$((Y - 6)),$((X + 28)),$((Y - 6)),refused,.*keep their own one-way" "one-way drag over the ramp alone not refused"
expect "try,road,$((X + 31)),$((Y - 9)),$((X + 38)),$((Y - 9)),refused,.*too long" "drag too long to bridge not refused"
expect "try,road,$((X + 31)),$((Y - 3)),$((X + 31)),$((Y + 1)),refused,.*cross roads only by bridge" "drag ending on the motorway not refused"
expect "try,road,$((X + 26)),$((Y + 7)),$((X + 30)),$((Y + 7)),refused,.*remove road first" "drag onto a junction not refused"
expect "try,house,$((X + 29)),$((Y + 10)),.*ok" "house not placed"
expect "try,road,$((X + 26)),$((Y + 10)),$((X + 31)),$((Y + 10)),refused,.*demolished" "drag onto a house not refused"
expect "try,road,$((X + 31)),$((Y + 8)),$((X + 37)),$((Y + 8)),ok" "drag over parted sides"
expect "info,$((X + 28)),$((Y - 6)),.*drd,0,.*kind,ramp" "ramp's one-way changed"
for tile in "$((X + 29)),$((Y - 6))" "$((X + 30)),$((Y - 6))" "$((X + 27)),$((Y - 8))" "$((X + 29)),$((Y - 8))"; do
	expect "info,$tile,.*drd,[12]," "no one-way on $tile"
done
# The one-way drag goes on past its bridge to a dead end, which never takes a one-way.
expect "info,$((X + 30)),$((Y - 8)),type,ROAD,bits,8," "one-way drag stopped at its bridge"
# Each slip junction keeps the crossing road's crosswalks alone. The bound reaches a ramp 16 tiles on and not 17. A
# hairpin over a bridge counts. While its ramp stands, the T east of diamond 2 has no crosswalk on its east arm and its
# stop's walkers go round, and each change floods the stop's zone again.
expect_m2() {
	grep -q "$1" "$W/m2.txt" || { echo "diamond: FAIL $2"; failed=1; }
}
while read -r _ _ what x0 y0 x1 y1; do
	expect "try,$what,$x0,$y0,${x1:-$x0},${y1:-$y0},ok" "crosswalk case $what $x0 $y0 refused"
done <<< "$xwalks"
for tile in "$D1,$((Y - 3))" "$D1,$((Y + 4))" "$D2,$((Y - 5))" "$D2,$((Y + 6))"; do
	expect_m2 "^motorway,info,$tile,.*,crosswalks,5,drawn,5," "slip junction $tile crosswalks"
done
expect_m2 "^motorway,info,$((X + 8)),$((Y - 10)),.*,crosswalks,3,drawn,3," "ramp 16 tiles on kept its crosswalk"
expect_m2 "^motorway,info,$((X + 3)),$((Y + 1)),.*kind,ramp," "no ramp 17 tiles on"
expect_m2 "^motorway,info,$((X + 10)),$((Y + 11)),.*,crosswalks,14,drawn,14," "ramp 17 tiles on dropped a crosswalk"
expect_m2 "^motorway,info,$((X + 9)),$((Y + 4)),.*,crosswalks,4,drawn,4," "junction between two ramps kept a crosswalk"
expect_m2 "^motorway,info,$((X + 14)),$((Y + 5)),.*,crosswalks,12,drawn,12," "hairpin over a bridge kept its crosswalk"
for what in "pave,$((X + 51)),$((Y - 10))" "road,$((X + 60)),$((Y - 1))" "roadremove,$((X + 60)),$((Y - 1))"; do
	expect_m2 "^motorway,try,$what,.*,ok" "$what refused"
done
arms=$(grep "^motorway,info,$((X + 52)),$((Y - 6))," "$W/m2.txt" | sed 's/.*,crosswalks,//' | tr '\n' ';' || true)
[ "$arms" = "11,drawn,11,walk,walk arms 0 edges 0;9,drawn,9,walk,walk arms 2 edges 0;11,drawn,11,walk,walk arms 0 edges 0;" ] ||
	{ echo "diamond: FAIL the T beside the stop read $arms"; failed=1; }
for tile in "$((X + 53)),$((Y - 5))" "$((X + 54)),$((Y - 4))"; do
	read -r before ramp after <<< "$(grep "^walkat,0,$tile," "$W/m2.txt" | cut -d, -f5 | tr '\n' ' ' || true)" || true
	[[ "$before" =~ ^[0-9]+$ && "$ramp" =~ ^[0-9]+$ ]] && (( ramp > before )) && [ "$after" = "$before" ] ||
		{ echo "diamond: FAIL the stop's zone at $tile went $before, $ramp, $after"; failed=1; }
done
[ "$(grep -c "^walkstale,stations [0-9]*,differ 0," "$W/m2.txt")" -eq 3 ] || { echo "diamond: FAIL a walk zone left stale"; failed=1; }
# The estimate a shift drag shows is what the drag spends, its bridge included.
[[ "$(grep -h "^motorway,cost," "$W/m1.txt")" =~ estimate,([0-9]+),spent,([0-9]+) ]] && [ "${BASH_REMATCH[1]}" = "${BASH_REMATCH[2]}" ] ||
	{ echo "diamond: FAIL the estimate differs from the cost"; failed=1; }
! grep -q "DIAM fail\|DIAM lost" "$W/run.log" && ! grep -v "^motorway,try," "$W"/m*.txt | grep -q "refused" || { echo "diamond: FAIL a refusal, build failure or lost bus"; failed=1; }
last_moves=$(grep -h "DIAM moves" "$W/run.log" | tail -1)
[[ "$last_moves" == *"wrong 0 stuck 0"* ]] && ! grep -q "DIAM stuck" "$W/run.log" || { echo "diamond: FAIL wrong-way or stuck buses"; failed=1; }
[ "$(grep -c "DIAM moves" "$W/run.log")" -ge 3 ] || { echo "diamond: FAIL the AI stopped reporting"; failed=1; }
[[ "$last_moves" =~ right\ ([0-9]+) ]] && (( BASH_REMATCH[1] > 500 )) || { echo "diamond: FAIL too few moves checked"; failed=1; }
! [[ "$last_moves" =~ (exit|entry)\ [AB][12]\ 0(,|$) ]] || { echo "diamond: FAIL an exit or entry unused"; failed=1; }
checks_ok=$(cat "$W"/m*.txt | grep -c "^Peep homes ok" || true)
[ "$checks_ok" -eq 1 ] || { echo "diamond: FAIL peeps_check"; failed=1; }
! cat "$W"/m*.txt | grep -qi "cache\|desync\|mismatch" || { echo "diamond: FAIL check_caches"; failed=1; }
[ "$failed" -eq 0 ] && echo "diamond: all checks ok"
exit "$failed"
