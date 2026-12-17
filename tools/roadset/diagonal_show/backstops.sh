#!/usr/bin/env bash
# Usage: backstops.sh <work dir> <binary>. The light's backstop cases headless on the flat scene map (BackstopShow):
# a bus bound for a full bay off lit 40,40 waits at its line past the backstop while a bus crosses, a bus held at the
# edge of junction 39,90 before lit 40,90 is let in there, a lorry passes one bound for a full yard off lit 40,140,
# a semi bound for a full yard one tile past lit 40,190 waits at its line while the lorry behind it passes, and an
# orderless lorry waits inside the box lit at 39,240 for a full yard while buses cross past it.
# ROAD_SIDE picks the side. Runs MONTHS (5) and prints each month's backstop counts (backstops, backstopbefore),
# conflicts, stopped and planbreak, and the BKST lines. The box waiter reaches the yard by chance, as an orderless lorry
# picks its way at random, in month 6 to 8 on both sides, so MONTHS=12 shows it.
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")
fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf"
copy_grfs "$W"
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/BackstopShow" "$W/ai/"
# TRACE=1 logs every bus's tile, speed and state each 200 ticks.
[ -z "${TRACE:-}" ] || sed -i 's/^TRACE <- false;/TRACE <- true;/' "$W/ai/BackstopShow/main.nut"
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
infinite_money = true
[construction]
terraform_per_64k_frames = 1073741824
terraform_frame_burst = 32768
clear_per_64k_frames = 1073741824
clear_frame_burst = 32768
[economy]
max_town_heightlevel = 2
day_length_factor = 1
[vehicle]
road_side = ${ROAD_SIDE:-right}
never_expire_vehicles = true
[gui]
autosave_interval = 0
[newgrf]
peeps_industries.grf =
peeps_road_vehicles.grf =
peeps_roads.grf =
CFG
# The box case's straight crossing a diagonal at lit 40,240 (junction_scene.py's crossing block), laid as the AI's
# company once it runs, since the console lays roads as the first company.
cat > "$W/scripts/box.scr" <<'BOX'
peeps_diagroad build 40 240 40 240 upper
peeps_diagroad build 40 239 40 239 lower
peeps_diagroad build 41 239 41 239 upper
peeps_diagroad build 39 240 39 240 lower
peeps_diagroad build 39 241 39 241 upper
peeps_diagroad build 38 241 38 241 lower
peeps_motorway try road 41 238 41 234
peeps_motorway try road 38 242 38 246
peeps_motorway try road 34 240 45 240
BOX
{
	echo "peeps_drivers waive"
	echo "start_ai BackstopShow"
	echo "peeps_later 50 exec scripts/box.scr"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"
steps=$'1 peeps_lights 1 40 40\n1 peeps_lights 1 40 90\n1 peeps_lights 1 40 140\n1 peeps_lights 1 40 190\n1 peeps_lights 1 40 240\n1 peeps_lights reset\n'
# DUMP=1 writes the vehicles on both junctions and their arms to dump.txt every 100 ticks of months 2 to 4, from the lights on.
if [ -n "${DUMP:-}" ]; then
	{
		echo "script dump.txt"
		echo "echo dumpstart"
		for t in 40,39 40,40 40,41 41,40 39,40 38,90 39,90 40,90 41,90; do echo "peeps_lights tile ${t%,*} ${t#*,}"; done
		echo "script"
	} > "$W/scripts/dump.scr"
	for m in 2 3 4; do for t in $(seq 50 100 2250); do steps+="$m peeps_later $t exec scripts/dump.scr"$'\n'; done; done
fi
month_scripts "$W/scripts" "${MONTHS:-5}" $'getdate\npeeps_lights list\ncheck_caches' $'quit' "$steps"
(cd "$W" && PEEPS_TEST=1 exec timeout 600 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G 7 -d script=5 > run.log 2>&1) || echo "game exit $?"
for f in "$W"/m*.txt; do
	echo "$(basename "$f") $(grep -h "^lights,count" "$f" | grep -o "conflicts,[0-9]*\|stopped,[0-9]*\|backstops,[0-9]*\|longestwait,[0-9]*\|waittile,[^,]*\|backstopbefore,[0-9]*\|planbreak[a-z]*,[0-9]*" | tr '\n' ' ')"
done
grep -ho "BKST .*" "$W/run.log" || true
