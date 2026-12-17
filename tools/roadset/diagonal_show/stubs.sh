#!/usr/bin/env bash
# Usage: stubs.sh <work dir> <binary>. Lays stubs_scene.py's junction tiles with an open stub headless on the flat
# 256x256 scene map (testlib.sh scene_map), once per roadside, then stub_drags.scr: drags that start or end on a road
# tile where their piece would be a dead end (a street's last tile at the start, at the end and one-way, a branch off
# a run), which must leave that tile alone, one-way drags off and onto a one-way run's end, which must take its way,
# drags that turn off where a road comes into its last tile, which must put their piece in that tile's place (a half
# end, the drag's far end, a one-way end by a one-way and a plain drag, a town's end) while one from the middle of a
# road or off a diagonal junction's side street makes a junction, and a run bending into the paved tile before a lay-by stop. Saves
# save/stubs.sav for bend_shots.sh (SHOT_SAVE=stubs). Fails on a refused build, a tile whose `ends` or `info` differ
# from the expected text, or a stub that draws a crosswalk. The BendsIdle AI owns the company the console builds as.
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai"
copy_grfs "$W"
cp -r "$here/BendsIdle" "$W/ai/"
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

# Each block's north tile and roadside, clear of the scene map's town pocket.
BLOCKS=("30 20 grass" "30 80 paved")
: > "$W/expect.txt"
: > "$W/views.txt"
: > "$W/nocross.txt"
{
	echo "script m1.txt"
	# The game takes a junction's dead piece up, and the scene is the look of one it has not reached yet. The switch
	# stays on to the save, since switching back takes up every piece laid this tick.
	echo "peeps_diagroad nubs keep"
	for spec in "${BLOCKS[@]}"; do
		read -r bx by look <<< "$spec"
		mkdir -p "$W/scene_$look"
		python3 "$here/stubs_scene.py" "$bx" "$by" "$W/scene_$look"
		cat "$W/scene_$look/build_lines.txt"
		echo "peeps_diagroad look $bx $by $((bx + 150)) $((by + 56)) $look"
		while read -r x y want; do
			echo "peeps_diagroad ends $x $y"
			echo "ends $x $y $want" >> "$W/expect.txt"
		done < "$W/scene_$look/expect.txt"
		while read -r x y bits; do
			echo "peeps_diagroad info $x $y"
		done < "$W/scene_$look/nocross.txt"
		cat "$W/scene_$look/nocross.txt" >> "$W/nocross.txt"
		sed "s/^/${look}_/" "$W/scene_$look/views.txt" >> "$W/views.txt"
	done
	cat "$here/stub_drags.scr"
	while read -r kind x y want; do
		echo "peeps_diagroad $kind $x $y"
	done < "$here/stub_drags_expect.txt"
	cat "$here/stub_drags_expect.txt" >> "$W/expect.txt"
	cat "$here/stub_drags_views.txt" >> "$W/views.txt"
	echo "script"
	printf 'save stubs\nquit\n'
} > "$W/scripts/m1.scr"

(cd "$W" && exec timeout 600 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-5}" > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=
[ -f "$W/save/stubs.sav" ] || { echo "stubs: no save"; exit 1; }
failed=0
while read -r kind x y want; do
	lines=$(grep "^diagroad,$kind,$x,$y," "$W/m1.txt" || true)
	grep -qF "$want" <<< "$lines" || { echo "stubs: FAIL $kind $x $y wants $want, got ${lines:-nothing}"; failed=1; }
done < "$W/expect.txt"
while read -r x y bits; do
	drawn=$(grep -m1 "^diagroad,info,$x,$y," "$W/m1.txt" | sed 's/.*,crosswalks,//' || true)
	[ -n "$drawn" ] || { echo "stubs: FAIL info $x $y printed nothing"; failed=1; continue; }
	(( (drawn & bits) == 0 )) || { echo "stubs: FAIL stub $x $y draws crosswalks $drawn on its bits $bits"; failed=1; }
done < "$W/nocross.txt"
if grep -q "refused" "$W/m1.txt"; then
	grep -h "refused" "$W/m1.txt" | sed 's/^/stubs: FAIL /'
	failed=1
fi
[ "$failed" -eq 0 ] && echo "stubs: ends and crosswalks ok, save/stubs.sav"
exit "$failed"
