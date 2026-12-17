#!/usr/bin/env bash
# Usage: caps.sh <work dir> <binary>. Drives buses and semis through pair caps (docs/roads-diagonal-tests.md) on the
# flat 256x256 scene map headless, on the right (ROAD_SIDE=left drives the left, where the loops' ways no longer fit).
# Each block is run.sh's pair hung off a one-way loop, with a stop on its way down and one on its way up, so a vehicle
# runs into the pair's way in, turns across the cap on the pair's last tile before the cut, and leaves on the way out.
# Blocks vary the pair's ends so every cap kind turns a vehicle, or put a tile kind on the cut tile, and blocks with no
# vehicles check where no cap draws. JunctionShow runs one vehicle per block. Runs 4 months and checks each block's cap
# and turning edges, trips, stuck vehicles, positions and jumps on pieces, the drawn asphalt and caches, and saves
# save/caps.sav.
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")
fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/scene"
copy_grfs "$W"
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/JunctionShow" "$W/ai/"
scene_map "$W/scene_map.png"

# Each block lays its roads at offsets from its origin BX BY. ROT=1 turns the block a quarter, so its pair holds left
# and right pieces and the cut carriageway is the first piece: the cap kinds where the first ends open.
BX=0 BY=0 ROT=0
xy() {
	if [ "$ROT" -eq 1 ]; then echo "$((BX + $2)) $((BY + 24 - $1))"; else echo "$((BX + $1)) $((BY + $2))"; fi
}
piece() {
	[ "$ROT" -eq 1 ] || { echo "$1"; return; }
	case "$1" in upper) echo right ;; lower) echo left ;; right) echo lower ;; left) echo upper ;; esac
}
build() { echo "peeps_diagroad build $(xy "$1" "$2") $(xy "$3" "$4") $(piece "$5")"; }
cut() { echo "peeps_diagroad remove $(xy "$1" "$2") $(xy "$1" "$2") $(piece "$3")"; }
try() { echo "peeps_motorway try $1 $(xy "$2" "$3") $(xy "$4" "$5")"; }
road() { try road "$@"; }
raise() { echo "peeps_diagroad raise $(xy "$1" "$2") $3"; }
oneway() { try oneway "$@"; }
# run.sh's pair, driven on the right: the way in spreads into the straight east, the way out into the one down from
# the north at x $1. The loop's ways down and up are one-way round their stops from y $2 on the north road, so no
# vehicle turns short of the pair, and the depot stands on the two-way road across the top. Where the way out starts a
# tile in, its partner's far end spreads at the cap tile (9,17). SHORT=1 ends the way in on the cap tile and the way
# out a tile past it, so nothing stands on the cut tile's south and east corners.
SHORT=0
pair() {
	local nx=$1
	if [ "$SHORT" -eq 1 ]; then
		build 10 16 9 17 lower
		build 10 16 8 17 upper
	else
		build 10 16 7 20 lower
	fi
	if [ "$SHORT" -eq 1 ]; then :; elif [ "$nx" -eq 10 ]; then build 10 16 6 19 upper; else build 9 17 6 19 upper; fi
	if [ "$nx" -eq 8 ]; then
		build 9 16 9 16 right
		build 8 16 8 16 left
		road 8 6 8 15
	else
		road "$nx" 6 "$nx" 16
	fi
	oneway "$nx" "${2:-15}" "$nx" 8
}
# The way down to the straight east of the pair, from the top of the way up.
east_loop() {
	road 10 16 14 16
	road 14 16 14 6
	road 14 6 "$1" 6
	oneway 14 8 14 14
}
# The way in cut at (9,18), so the pair's last tile (9,17) turns it under its cap.
case_one() {
	pair "${1:-10}" "${2:-15}"
	east_loop "${1:-10}"
	[ "$SHORT" -eq 1 ] || cut 9 18 upper
}
v_corner() {
	pair 10
	cut 9 18 upper
	# The second carriageway's end meets this run at a right angle, whose other end runs on.
	build 11 16 14 19 right
	road 14 20 14 22
	road 14 22 18 22
	road 18 22 18 6
	road 18 6 10 6
	oneway 18 8 18 20
}
# A case 1 block with tile kind $1 on the cut tile, which both open ends of the cut carriageway face: the way in's end
# at the tile's north west edge, the far part's at its north east edge (RoadHalfPiecePairTurnsAt).
beyond() {
	case_one
	local tx=9 ty=18
	case "$1" in
		depotback) try roaddepot $tx $ty $tx $((ty + 1)) ;;
		depotside) try roaddepot $tx $ty $((tx + 1)) $ty ;;
		rail) try rail $tx $ty $tx $((ty + 3)) ;;
		stopacross)
			try stub $tx $ty $((tx + 2)) $ty
			try stop $tx $ty $((tx + 1)) $ty
			;;
		onewayin)
			road $tx $ty $tx $((ty + 3))
			oneway $tx $((ty + 3)) $tx $ty
			;;
		crossx)
			try rail $tx $ty $((tx + 1)) $ty
			road $tx $ty $((tx + 2)) $ty
			;;
		# A steep slope would lift the pair tile's corner too, so one corner rises.
		slope) raise $tx $ty s ;;
		canal) try canal $tx $ty $tx $ty ;;
		land) try land $tx $ty $tx $ty ;;
		raildepot) try raildepot $tx $ty $tx $((ty + 1)) ;;
		bridgetoward) try roadbridge $tx $ty $tx $((ty + 3)) ;;
		bridgeaway) try roadbridge $tx $ty $tx $((ty - 4)) ;;
		baytoward) try bay $tx $ty $tx $((ty - 1)) ;;
	esac
}
# Lays block $1 at BX BY.
lay() {
	case "${1%semi}" in
		case1) case_one ;;
		near)
			case_one
			road 12 16 12 19
			;;
		v) v_corner ;;
		# Both carriageways cut, so both end open on (9,17).
		both)
			case_one
			cut 8 17 lower
			;;
		# The way out starts at the cap tile, spreading there into a straight or a V.
		straight) case_one 9 ;;
		vpartner) case_one 8 ;;
		# A crossing road meets the way in's end, so no cap draws there, and a side road off the way in leads to the
		# north road below its one-way run: the vehicles' only way back.
		crossy)
			case_one 10 13
			try rail 9 18 9 21
			road 9 18 9 21
			road 12 16 12 14
			road 12 14 10 14
			;;
		# The cut tile is the map's void edge row.
		edge) SHORT=1 case_one ;;
		# A house on the cut tile. A tile a road scene casts on takes no new house, so it stands before the pair.
		house)
			echo "setting economy.place_houses 2"
			try house 9 18 9 18
			SHORT=1 case_one
			;;
		trees)
			try tree 6 15 12 20
			case_one
			;;
		# A hill rising from the cut tile, with a tunnel into it toward the pair.
		tunneltoward)
			SHORT=1 case_one
			raise 9 19 n
			raise 10 19 n
			raise 9 20 n
			raise 10 20 n
			try tunnel 9 18 9 18
			;;
		*) beyond "${1%semi}" ;;
	esac
}
# The north road's x and the way up's x a block's stops stand on.
north_x() {
	case "${1%semi}" in straight) echo 9 ;; vpartner) echo 8 ;; *) echo 10 ;; esac
}
up_x() {
	case "${1%semi}" in v) echo 18 ;; *) echo 14 ;; esac
}
# Block name, origin on a 30 tile grid clear of the scene map's town pocket, turn, and the joined cap PairCapIndex
# gives the pair's last tile (9,17) with the edges it turns at, as a mask by DiagDirection. A block named after a tile
# kind lays it on the cut tile of a case 1 block.
BLOCKS=("case1 40 40 0 9 2" "case1semi 70 40 0 9 2" "near 100 40 0 9 2" "nearsemi 130 40 0 9 2"
	"both 160 40 0 0 3" "bothsemi 190 40 0 0 3" "v 40 80 0 9 2" "vsemi 70 80 0 9 2"
	"depotback 100 80 0 9 2" "depotbacksemi 130 80 0 9 2" "depotside 160 80 0 9 2" "straight 190 80 0 11 2"
	"depotsidesemi 40 120 0 9 2" "rail 70 120 0 9 2" "railsemi 100 120 0 9 2" "stopacross 130 120 0 9 2"
	"stopacrosssemi 160 120 0 9 2" "straightsemi 190 120 0 11 2" "vpartner 70 160 0 12 2" "vpartnersemi 100 160 0 12 2"
	"case1 130 160 1 35 4" "case1semi 160 160 1 35 4" "both 190 160 1 34 6" "bothsemi 40 190 1 34 6"
	"straight 70 190 1 37 4" "straightsemi 100 190 1 37 4" "vpartner 130 190 1 38 4" "vpartnersemi 160 190 1 38 4"
	"crossx 10 10 0 9 2" "crossxsemi 40 10 0 9 2" "crossy 70 10 0 -1 0" "crossysemi 100 10 0 -1 0"
	"slope 130 10 0 9 2" "slopesemi 160 10 0 9 2" "canal 190 10 0 9 2" "canalsemi 10 40 0 9 2"
	"bridgeaway 10 70 0 9 2" "bridgeawaysemi 10 100 0 9 2" "house 10 130 0 9 2" "housesemi 10 160 0 9 2"
	"edge 40 237 0 9 2" "edgesemi 70 237 0 9 2" "land 190 190 0 9 2" "raildepot 100 220 0 9 2" "trees 190 220 0 9 2")
# Blocks whose cut tile meets a road no vehicle may enter from the pair, or leave by: no cap there, so no vehicle is
# sent.
SHUT=("bridgetoward 10 190 0 -1 0" "baytoward 130 220 0 -1 0" "tunneltoward 160 220 0 -1 0" "onewayin 40 160 0 -1 0")
{
	for block in "${BLOCKS[@]}" "${SHUT[@]}"; do
		read -r name BX BY ROT _ <<< "$block"
		lay "$name"
	done
	echo "peeps_diagroad look 0 0 210 255 paved"
} > "$W/scene/build_lines.txt"
{
	for block in "${BLOCKS[@]}" "${SHUT[@]}"; do
		read -r name BX BY ROT _ <<< "$block"
		for dx in 5 6 7 8 9 10 11 12 13 14; do
			for dy in 12 13 14 15 16 17 18 19 20; do
				read -r tx ty <<< "$(xy $dx $dy)"
				if [ "$ty" -le 255 ]; then echo "peeps_diagroad ends $tx $ty"; fi
			done
		done
	done
} > "$W/scene/info_lines.txt"
tile_list() {
	local first=1
	for spot in "$@"; do
		read -r tx ty <<< "$(xy ${spot%,*} ${spot#*,})"
		[ "$first" -eq 1 ] || printf ', '
		printf '[%d, %d]' "$tx" "$ty"
		first=0
	done
}
{
	# The AI starts once the last block's way up is laid, read past its end tile, which offers no trackdir.
	read -r name BX BY ROT _ <<< "${SHUT[-1]}"
	read -r rx ry <<< "$(xy "$(up_x "$name")" 7)"
	echo "READY <- [$rx, $ry];"
	echo "BLOCKS <- ["
	for block in "${BLOCKS[@]}"; do
		read -r name BX BY ROT _ <<< "$block"
		semi=false
		[[ "$name" == *semi ]] && semi=true
		nx=$(north_x "$name")
		sx=$(up_x "$name")
		echo "	{name = \"$name$( [ "$ROT" -eq 1 ] && echo _turned)\", semi = $semi, depot = [$(tile_list 12,5 12,6)], arms = [[$(tile_list "$nx,10" "$nx,11")], [$(tile_list "$sx,12" "$sx,11")]]},"
	done
	echo "];"
	echo "JOIN <- [[200, 200], [202, 200]];"
	echo "JOINTS <- [];"
	echo "BENDS <- [];"
	echo "STUCK_TICKS <- 150;"
} > "$W/scene/scene.nut"
cp "$W/scene/scene.nut" "$W/ai/JunctionShow/"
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
competitor_speed = 4
infinite_money = true
[economy]
day_length_factor = 1
max_town_heightlevel = 2
[vehicle]
never_expire_vehicles = true
road_side = ${ROAD_SIDE:-right}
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
	echo "start_ai JunctionShow"
	echo "peeps_drivers waive"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"
month_lines() {
	case "$1" in
		1)
			cat "$W/scene/build_lines.txt" "$W/scene/info_lines.txt"
			echo "peeps_roadruns buses 30000 1"
			;;
		4)
			echo "check_caches"
			echo "peeps_check"
			echo "peeps_roadruns buses"
			echo "peeps_uturns"
			;;
	esac
}
for i in 1 2 3 4; do
	{
		echo "script m$i.txt"
		echo "getdate"
		month_lines "$i"
		echo "script"
		if [ "$i" -lt 4 ]; then echo "schedule on-next-calendar-month scripts/m$((i + 1)).scr"; else printf 'save caps\nquit\n'; fi
	} > "$W/scripts/m$i.scr"
done
(cd "$W" && exec timeout 900 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-5}" -d script=5 > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=
failed=0
! grep -h "^diagroad,\(build\|remove\|raise\|lower\)\|^motorway,try" "$W/m1.txt" | grep -v ",ok$" || { echo "caps: FAIL a refused build"; failed=1; }
# The pair's last tile before the cut draws the block's cap and turns at its edges, or neither where a road meets it.
for block in "${BLOCKS[@]}" "${SHUT[@]}"; do
	read -r name BX BY ROT cap turns <<< "$block"
	tile=$(xy 9 17)
	ends=$(grep -h "^diagroad,ends,${tile/ /,}," "$W/m1.txt" || true)
	[[ "$ends" == *",cap,$cap,turns,$turns" ]] || { echo "caps: FAIL $name (${tile/ /,}) wants cap $cap turning $turns, reads ${ends:-nothing}"; failed=1; }
done
# Every pair tile turns exactly at the edges its cap covers: none without a cap, by the cap's pair and end NE and SE,
# NW and SW, SW and SE, NW and NE.
# A pair and end's caps are numbered in runs of `PAIR_CAP_KINDS` (road_cmd.cpp).
kinds=17
while IFS=, read -r tile cap turns; do
	allowed=0
	[ "$cap" -ge 0 ] && allowed=$(( 3 * (cap / kinds == 0) | 12 * (cap / kinds == 1) | 6 * (cap / kinds == 2) | 9 * (cap / kinds == 3) ))
	if [ $((turns & ~allowed)) -ne 0 ] || { [ "$cap" -ge 0 ] && [ "$turns" -eq 0 ]; }; then
		echo "caps: FAIL $tile cap $cap turns at $turns"
		failed=1
	fi
done < <(sed -n 's/^diagroad,ends,\([0-9]*,[0-9]*\),.*,cap,\(-\?[0-9]*\),turns,\([0-9]*\).*/\1,\2,\3/p' "$W/m1.txt" | sed 's/,/:/')
{ grep -h "JNCT \(fail\|stuck\|buses\)" "$W/run.log" || true; } | sed -n 's/.*JNCT /caps: /;1,20p'
! grep -q "JNCT fail\|JNCT stuck" "$W/run.log" || { echo "caps: FAIL a failed build or a stuck vehicle"; failed=1; }
last_trips=$(grep -h "JNCT trips" "$W/run.log" | tail -1 | sed 's/.*JNCT trips //' || true)
[ -n "$last_trips" ] || { echo "caps: FAIL no trips line"; failed=1; }
# Each trip back to the first stop turns on the caps, so 6 trips turn there at least twice.
for entry in $last_trips; do
	name=${entry%=*}
	trips=${entry#*=}
	[ "$trips" -ge 6 ] || { echo "caps: FAIL $name made $trips trips"; failed=1; }
done
echo "caps: trips $last_trips"
joint=$(grep -h "^jointturns," "$W/m4.txt" || true)
IFS=, read -r _ _ _ _ _ _ _ _ jumps _ _ _ _ _ piece_jumps _ _ <<< "$joint"
echo "caps: jumps $jumps, steps over a unit on pieces $piece_jumps"
[ "$jumps" == 0 ] && [ "$piece_jumps" == 0 ] || { echo "caps: FAIL jumps on pieces"; failed=1; }
pieces=$(grep -h "^roadruns pieces" "$W/m4.txt" || true)
echo "caps: ${pieces#roadruns }"
[[ "$pieces" == *" 0 outside their half, 0 in no drive state, "* && "$pieces" != "roadruns pieces: 0 "* ]] || { echo "caps: FAIL positions on pieces"; failed=1; }
asphalt=$(grep -h "^roadruns asphalt" "$W/m4.txt" || true)
echo "caps: ${asphalt#roadruns }"
[[ "$asphalt" == *", 0 off the drawn asphalt"* && "$asphalt" != "roadruns asphalt: 0 "* ]] || { echo "caps: FAIL positions off the drawn asphalt"; failed=1; }
grep -q "^Peep homes ok" "$W/m4.txt" || { echo "caps: FAIL peeps_check"; failed=1; }
! grep -qi "cache\|desync\|mismatch" "$W/m4.txt" || { echo "caps: FAIL check_caches"; failed=1; }
[ "$failed" -eq 0 ] && echo "caps: all checks ok"
exit "$failed"
