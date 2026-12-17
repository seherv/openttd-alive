#!/usr/bin/env bash
# Usage: oneway.sh <work dir> <binary>. Lays a town's one-way loop of lone diagonal pieces (docs/roads-diagonal-tests.md)
# on the flat 256x256 scene map headless, from oneway_scene.py: four sides turning clockwise at four V tiles, set
# one way side by side as a player drags them, then a straight side road ending on three sides and a diagonal branch off
# a T on the fourth. JunctionShow runs a bus between each pair of side roads, so buses join the loop, run round it and
# leave it, through the branch both ways, and buses on a straight with a dead end across a junction's joint. Case rows
# check junctions on a company's and a town's run, a company's drag over a town's run and over its own junction, two
# runs crossing, pairs beside and on one-way runs, a corner turned on a company's run, one-tile clicks on each piece of
# a corner, a corner set both ways, a corner's joint closed and a drag the company cannot pay for. Runs 4 months, checks
# each tile's way, trips, no bus part against the way by track status and by the laid ways (oneway_dirs.py), positions
# and jumps on pieces, caches, and saves save/oneway.sav for bend_shots.sh (SHOT_SAVE=oneway).
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")
X=40
Y=60

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf" "$W/scene"
copy_grfs "$W"
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/JunctionShow" "$W/ai/"
python3 "$here/oneway_scene.py" "$X" "$Y" "$W/scene"
cp "$W/scene/scene.nut" "$W/ai/JunctionShow/"
# MIXED_BUSES=1 builds the buses from every passenger model in turn, as in junctions.sh.
echo "MIXED_BUSES <- $([ -n "${MIXED_BUSES:-}" ] && echo true || echo false);" >> "$W/ai/JunctionShow/scene.nut"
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
	# The scene lays its junctions a piece at a time, and its cases are lone pieces on a straight, dead pieces in play.
	echo "peeps_diagroad nubs keep"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"

month_lines() {
	case "$1" in
		1)
			cat "$W/scene/build_lines.txt" "$W/scene/info_lines.txt"
			echo "peeps_roadruns buses 30000 1"
			;;
		4)
			cat "$W/scene/info_lines.txt"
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
		if [ "$i" -lt 4 ]; then echo "schedule on-next-calendar-month scripts/m$((i + 1)).scr"; else printf 'save oneway\nquit\n'; fi
	} > "$W/scripts/m$i.scr"
done

(cd "$W" && exec timeout 900 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-5}" -d script=5 > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=

failed=0
{ grep -h "JNCT \(fail\|stuck\|buses\)" "$W/run.log" || true; } | sed 's/.*JNCT /oneway: /' | head -20
! grep -q "JNCT fail\|JNCT stuck" "$W/run.log" || { echo "oneway: FAIL a failed build or a stuck bus"; failed=1; }
last_trips=$(grep -h "JNCT trips" "$W/run.log" | tail -1 | sed 's/.*JNCT trips //' || true)
[ -n "$last_trips" ] || { echo "oneway: FAIL no trips line"; failed=1; }
# A bus counts a trip at each stop it reaches, the first from its depot, so 3 means it went round to both its stops.
for entry in $last_trips; do
	name=${entry%=*}
	trips=${entry#*=}
	[ "$trips" -ge 3 ] || { echo "oneway: FAIL $name made $trips trips"; failed=1; }
done
echo "oneway: trips $last_trips"
# Each case's command prints its result line, which must say ok, or refused with the error's words: "refused|words".
while IFS=$'\t' read -r prefix want; do
	got=$(grep -h -F "$prefix" "$W/m1.txt" | head -1 || true)
	result=${got#"$prefix"}
	status=${want%%|*}
	words=${want#"$status"}
	words=${words#|}
	[[ "$got" == "$prefix"* && ",$result" == *",$status"* && "$result" == *"$words"* ]] || { echo "oneway: FAIL case $prefix wants '$want', got '$got'"; failed=1; }
done < "$W/scene/expect.txt"
# Each tile holds its way as laid and after the buses ran: the info line ends with way,N.
checked=0
while read -r tile want; do
	for month in m1 m4; do
		got=$(grep -h "^diagroad,info,$tile," "$W/$month.txt" | head -1 | sed 's/.*,way,//; s/,.*//' || true)
		[ "$got" == "$want" ] || { echo "oneway: FAIL $tile holds way '$got' in $month, not $want"; failed=1; }
	done
	checked=$((checked + 1))
done < "$W/scene/ways.txt"
echo "oneway: ways checked on $checked tiles"
one_way=$(grep -h "^roadruns oneway" "$W/m4.txt" || true)
echo "oneway: ${one_way#roadruns oneway: }"
[[ "$one_way" == *" against the way"* && "$one_way" != "roadruns oneway: 0 "* && "$one_way" == *", 0 against the way"* ]] \
	|| { echo "oneway: FAIL bus parts against the way"; failed=1; }
python3 "$here/oneway_dirs.py" "$W/scene/piece_ways.txt" "$W/m4.txt" || failed=1
joint=$(grep -h "^jointturns," "$W/m4.txt" || true)
IFS=, read -r _ _ _ _ _ _ _ _ jumps _ _ _ _ _ piece_jumps _ _ <<< "$joint"
echo "oneway: jumps $jumps, steps over a unit on pieces $piece_jumps"
[ "$jumps" == 0 ] && [ "$piece_jumps" == 0 ] || { echo "oneway: FAIL jumps on pieces"; failed=1; }
pieces=$(grep -h "^roadruns pieces" "$W/m4.txt" || true)
echo "oneway: ${pieces#roadruns }"
[[ "$pieces" == *" 0 outside their half, 0 in no drive state, "* && "$pieces" != "roadruns pieces: 0 "* ]] || { echo "oneway: FAIL positions on pieces"; failed=1; }
# Every vehicle part on a piece tile stands on the asphalt its sprites draw (half_piece_sprites.py asphalt).
asphalt=$(grep -h "^roadruns asphalt" "$W/m4.txt" || true)
echo "oneway: ${asphalt#roadruns }"
[[ "$asphalt" == *", 0 off the drawn asphalt"* && "$asphalt" != "roadruns asphalt: 0 "* ]] || { echo "oneway: FAIL positions off the drawn asphalt"; failed=1; }
grep -q "^Peep homes ok" "$W/m4.txt" || { echo "oneway: FAIL peeps_check"; failed=1; }
! grep -qi "cache\|desync\|mismatch" "$W/m4.txt" || { echo "oneway: FAIL check_caches"; failed=1; }
[ "$failed" -eq 0 ] && echo "oneway: all checks ok"
exit "$failed"
