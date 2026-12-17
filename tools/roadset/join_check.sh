#!/usr/bin/env bash
# Usage: join_check.sh <dir> <binary>. Lays the pair cap and open end layouts on the scene map headless, shoots each at
# 1x, 2x and 4x with peeps_vehshot on its own Xvfb (SHOT_DISPLAY, default :68), then counts tile edge seams in the
# game's own pictures with join_seams.py. A stock road crossing shot beside them is the reference the counts calibrate on.
# JOIN_LABELS=<dir> shoots the labelled set instead, where each pixel is its class: <dir> holds road_lights.grf from
# light_sprites.py --labels and label_stand_ins.grf from label_stand_ins.py, which load only in this run's copy.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
source "$here/../testlib.sh"
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")
fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai"
copy_grfs "$W"
labels=${JOIN_LABELS:+$(realpath "$JOIN_LABELS")}
stand_ins=
if [ -n "$labels" ]; then
	binary=$(freeze_binary "$W" "$binary")
	cp "$labels/road_lights.grf" "$W/bin/baseset/road_lights.grf"
	cp "$labels/label_stand_ins.grf" "$W/newgrf/"
	stand_ins="label_stand_ins.grf ="
fi
cp -r "$here/diagonal_show/BendsIdle" "$W/ai/"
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
$stand_ins
CFG
python3 "$here/join_layout.py" lines > "$W/layout.txt"
printf 'start_ai BendsIdle\nschedule on-next-calendar-month scripts/m1.scr\n' > "$W/scripts/game_start.scr"
# The junction tip layout is a dead piece, which the game would take up before the shot.
{ echo "script m1.txt"; echo "peeps_diagroad nubs keep"; cat "$W/layout.txt"; echo "script"; printf 'save joins\nquit\n'; } > "$W/scripts/m1.scr"
(cd "$W" && PEEPS_TEST=1 exec timeout 300 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G 5 > "$W/lay.log" 2>&1) &
game=$!
kill_on_exit $game
wait $game
[ -f "$W/save/joins.sav" ] || { echo "layout save missing, see $W/lay.log" >&2; exit 1; }

SHOT_DISPLAY=${SHOT_DISPLAY:-:68}
if [ -e "/tmp/.X11-unix/X${SHOT_DISPLAY#:}" ]; then echo "display $SHOT_DISPLAY is taken, pick another SHOT_DISPLAY" >&2; exit 1; fi
Xvfb "$SHOT_DISPLAY" -screen 0 1280x800x24 -nolisten tcp > "$W/xvfb.log" 2>&1 &
xvfb=$!
kill_on_exit $xvfb
for _ in $(seq 50); do [ -e "/tmp/.X11-unix/X${SHOT_DISPLAY#:}" ] && break; sleep 0.1; done
{ echo "peeps_diagroad nubs keep"; echo pause; python3 "$here/join_layout.py" shots; } > "$W/scripts/game_start.scr"
: > "$W/gui.cfg"
(cd "$W" && DISPLAY=$SHOT_DISPLAY PEEPS_TEST=1 exec "$binary" -x -c "$W/gui.cfg" -g "$W/save/joins.sav" -v sdl -b 8bpp-optimized -s null -m null -r 1280x800 > "$W/gui.log" 2>&1) &
gui=$!
kill_hard_on_exit $gui
last=$(python3 "$here/join_layout.py" last)
for _ in $(seq 1200); do
	[ -f "$W/screenshot/$last.txt" ] && grep -q '^end' "$W/screenshot/$last.txt" && break
	kill -0 $gui 2>/dev/null || { echo "game exited, see $W/gui.log" >&2; exit 1; }
	sleep 0.1
done
kill -9 $gui 2>/dev/null || true
grep -q '^end' "$W/screenshot/$last.txt" || { echo "shots not written in 120 s, see $W/gui.log" >&2; exit 1; }
uv run --with pillow --with numpy python "$here/join_seams.py" "$W" ${labels:+labels}
