#!/usr/bin/env bash
# Usage: motorway.sh <work dir> <binary>. Lays diagonal motorway on the flat 256x256 scene map headless, from
# motorway_scene.py: an upright stretch whose sides pair on each tile and a level one whose sides run a tile row apart,
# each bent from straights along X at one end and along Y at the other, with a raise on a bare half refused, then each
# refusal round a lone diagonal motorway piece, and turns the road side left and back before any bus exists.
# MotorwayDiagShow closes each block's ends with a road loop and a stop and runs three buses end to end per block. Runs
# 3 months and fails on a case result other than wanted, a join case whose tiles differ, a motorway trackdir the road
# side change turns, a bus that makes under 4 trips, stands or gets lost, a cap or a turn at an open pair, a bus part
# against a piece's way or off its half, a jump on pieces, or a stale cache. Saves save/motorway.sav for bend_shots.sh
# (SHOT_SAVE=motorway).
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")
X=44
Y=132

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf" "$W/scene"
copy_grfs "$W"
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/MotorwayDiagShow" "$W/ai/"
python3 "$here/motorway_scene.py" "$X" "$Y" "$W/scene"
cp "$W/scene/scene.nut" "$W/ai/MotorwayDiagShow/"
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
[construction]
terraform_frame_burst = 32768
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
	echo "start_ai MotorwayDiagShow"
	echo "peeps_drivers waive"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"

month_lines() {
	case "$1" in
		1)
			cat "$W/scene/build_lines.txt" "$W/scene/info_lines.txt"
			# The buses come once the AI sees the motorway, ticks later, so the road side changes with none about.
			echo "peeps_motorway ways"
			echo "setting vehicle.road_side left"
			echo "setting vehicle.road_side"
			echo "peeps_motorway ways"
			echo "setting vehicle.road_side right"
			echo "peeps_roadruns buses 30000 1"
			;;
		3)
			cat "$W/scene/info_lines.txt"
			echo "check_caches"
			echo "peeps_check"
			echo "peeps_roadruns buses"
			echo "peeps_uturns"
			;;
	esac
}
for i in 1 2 3; do
	{
		echo "script m$i.txt"
		echo "getdate"
		month_lines "$i"
		echo "script"
		if [ "$i" -lt 3 ]; then echo "schedule on-next-calendar-month scripts/m$((i + 1)).scr"; else printf 'save motorway\nquit\n'; fi
	} > "$W/scripts/m$i.scr"
done

(cd "$W" && exec timeout 900 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-5}" -d script=5 > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=

failed=0
{ grep -h "MDSH \(fail\|stuck\|lost\)" "$W/run.log" || true; } | sed 's/.*MDSH /motorway: /' | head -20
! grep -q "MDSH fail\|MDSH stuck\|MDSH lost" "$W/run.log" || { echo "motorway: FAIL a failed build, a stuck or a lost bus"; failed=1; }
last_trips=$(grep -h "MDSH trips" "$W/run.log" | tail -1 | sed 's/.*MDSH trips //' || true)
[ -n "$last_trips" ] || { echo "motorway: FAIL no trips line"; failed=1; }
# A trip counts at each stop reached, the first from the depot, so 4 means a bus drove both sides of its block.
for entry in $last_trips; do
	name=${entry%=*}
	trips=${entry#*=}
	[ "$trips" -ge 4 ] || { echo "motorway: FAIL $name made $trips trips"; failed=1; }
done
echo "motorway: trips $last_trips"
# Each case's command prints its result line, which must say ok, or refused with the error's words: "refused|words".
cases=0
while IFS=$'\t' read -r prefix want; do
	got=$(grep -h -F "$prefix" "$W/m1.txt" | head -1 || true)
	result=${got#"$prefix"}
	status=${want%%|*}
	words=${want#"$status"}
	words=${words#|}
	[[ "$got" == "$prefix"* && ",$result" == *",$status"* && "$result" == *"$words"* ]] || { echo "motorway: FAIL case $prefix wants '$want', got '$got'"; failed=1; }
	cases=$((cases + 1))
done < "$W/scene/expect.txt"
echo "motorway: $cases cases checked"
# Bend partners laid a piece at a time draw as a pair: each partner's cut is variant 2 or 3.
stubs=0
while IFS=$'\t' read -r prefix track; do
	got=$(grep -h -F "$prefix" "$W/m1.txt" | head -1 || true)
	[[ "$got" =~ ,track,$track,ends,[a-z_]+,[a-z_]+,drive,[0-9]+,[0-9]+,cut,[23], ]] || { echo "motorway: FAIL bend partner draws lone: $got"; failed=1; }
	stubs=$((stubs + 1))
done < "$W/scene/stubs.txt"
echo "motorway: $stubs bend partners laid piece by piece draw as pairs"
# A side dragged in two steps is one road: each join row's info line must hold the row's words.
joins=0
while IFS=$'\t' read -r prefix want; do
	got=$(grep -h -F "$prefix" "$W/m1.txt" | head -1 || true)
	[[ "$got" == *"$want"* ]] || { echo "motorway: FAIL join leaves '$got', wants $prefix with '$want'"; failed=1; }
	joins=$((joins + 1))
done < "$W/scene/joins.txt"
echo "motorway: $joins join tiles checked"
# Every side stores its way, so the road side change in month 1 turns no trackdir on any motorway tile.
mapfile -t ways < <(grep -h "^motorway,ways," "$W/m1.txt" || true)
echo "motorway: ways ${ways[0]-none}"
[ "${#ways[@]}" -eq 2 ] && [ "${ways[0]}" == "${ways[1]}" ] && [[ "${ways[0]}" != *",pairs,0,"* ]] || { echo "motorway: FAIL ways after the road side change: ${ways[1]-none}"; failed=1; }
grep -q "road_side' is: 'left'" "$W/m1.txt" || { echo "motorway: FAIL the road side did not change"; failed=1; }
one_way=$(grep -h "^roadruns oneway" "$W/m3.txt" || true)
echo "motorway: ${one_way#roadruns oneway: }"
[[ "$one_way" == *", 0 against the way"* && "$one_way" != "roadruns oneway: 0 "* ]] || { echo "motorway: FAIL bus parts against the way"; failed=1; }
joint=$(grep -h "^jointturns," "$W/m3.txt" || true)
IFS=, read -r _ _ _ _ _ _ _ _ jumps _ _ _ _ _ piece_jumps _ _ <<< "$joint"
echo "motorway: jumps $jumps, steps over a unit on pieces $piece_jumps"
[ "$jumps" == 0 ] && [ "$piece_jumps" == 0 ] || { echo "motorway: FAIL jumps on pieces"; failed=1; }
pieces=$(grep -h "^roadruns pieces" "$W/m3.txt" || true)
echo "motorway: ${pieces#roadruns }"
[[ "$pieces" == *" 0 outside their half, 0 in no drive state, "* && "$pieces" != "roadruns pieces: 0 "* ]] || { echo "motorway: FAIL positions on pieces"; failed=1; }
asphalt=$(grep -h "^roadruns asphalt" "$W/m3.txt" || true)
echo "motorway: ${asphalt#roadruns }"
[[ "$asphalt" == *", 0 off the drawn asphalt"* && "$asphalt" != "roadruns asphalt: 0 "* ]] || { echo "motorway: FAIL positions off the drawn asphalt"; failed=1; }
# A motorway pair open past its tile has no cap and turns no vehicle across the median.
open_pair=$(grep -h "^diagroad,ends," "$W/m3.txt" | head -1 || true)
echo "motorway: open pair ${open_pair#diagroad,ends,}"
[[ "$open_pair" == *",open,"* && "$open_pair" == *",cap,-1,turns,0"* ]] || { echo "motorway: FAIL a cap or a turn at an open motorway pair"; failed=1; }
grep -q "^Peep homes ok" "$W/m3.txt" || { echo "motorway: FAIL peeps_check"; failed=1; }
! grep -qi "cache\|desync\|mismatch" "$W/m3.txt" || { echo "motorway: FAIL check_caches"; failed=1; }
[ "$failed" -eq 0 ] && echo "motorway: all checks ok"
exit "$failed"
