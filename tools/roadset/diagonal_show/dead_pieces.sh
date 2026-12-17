#!/usr/bin/env bash
# Usage: dead_pieces.sh <work dir> <binary>. Runs dead_pieces.scr headless on the flat scene map (testlib.sh
# scene_map): builds and removals that leave a piece dead on a junction tile, which the game must take up, and builds
# that must keep their piece, and drags off a road's last tile that stop on the next tile, which must give the tile its
# straight back. A month later it lets the game take up a piece kept by `peeps_diagroad nubs keep`, and a
# month after that reads the tile, which only the tile loop can have cleared. Fails on a line of
# dead_pieces_expect.txt (section, text the section's log must hold) that is missing, or when the drag that stops
# short on bulldozed land costs anything but its 9 road bits, the dead piece's one not among them.
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/ai"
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
{
	echo "script m1.txt"
	cat "$here/dead_pieces.scr"
	echo "script"
	echo "schedule on-next-calendar-month scripts/m2.scr"
} > "$W/scripts/m1.scr"
printf 'peeps_diagroad nubs take\nschedule on-next-calendar-month scripts/m3.scr\n' > "$W/scripts/m2.scr"
printf 'script m3.txt\necho "== kept_then_taken"\npeeps_diagroad info 160 33\nscript\nquit\n' > "$W/scripts/m3.scr"

(cd "$W" && PEEPS_TEST=1 exec timeout 600 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-5}" > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=
[ -f "$W/m3.txt" ] || { echo "dead pieces: the game never reached its third month, see $W/run.log"; exit 1; }
cat "$W/m1.txt" "$W/m3.txt" > "$W/log.txt"

# section <name>: the log lines between `== <name>` and the next section.
section() {
	awk -v name="$1" '/== / { on = ($NF == name); next } on' "$W/log.txt"
}
# spent <name>: what the company paid between the section's two `companies` lines.
spent() {
	section "$1" | grep -o 'Money: -\?[0-9]*' | awk '{ money[NR] = $2 } END { print money[1] - money[2] }'
}
failed=0
while read -r name want; do
	section "$name" | grep -qF "$want" || { echo "dead pieces: FAIL $name wants $want, got:"; section "$name" | sed 's/^/  /'; failed=1; }
done < "$here/dead_pieces_expect.txt"
lone=$(spent lone_click)
short=$(spent drag_stops_short)
[ "$lone" -gt 0 ] || { echo "dead pieces: FAIL a lone piece cost $lone"; failed=1; }
# A lone piece is 2 road bits. The drag lays 4 such pieces and one more bit on the road it crosses.
[ $((short * 2)) -eq $((lone * 9)) ] || { echo "dead pieces: FAIL the drag that stops short cost $short, 9 road bits cost $((lone * 9 / 2))"; failed=1; }
[ "$failed" -eq 0 ] && echo "dead pieces: ok, a lone piece $lone, the short drag $short"
exit "$failed"
