#!/usr/bin/env bash
# Usage: run.sh <work dir> [months]. Plays the sand dredging scene on the fishing crews map, its sea open to the edge,
# from 2020 at day length 76 with the industry, house and ship sets and the SandDredge AI headless, breakdowns off. The
# AI funds a glass works and two sand banks, one worked by a dredger and one by nobody (SandDredge/main.nut). Each month
# logs every crew (`peeps_crew`) to m<N>.txt, which check.py reads. The end save, save/sanddredge.sav, serves
# screenshots. PEEPS_BINARY picks a frozen game, else it freezes the live build.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
months=${2:-6}

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf"
for grf in "$ROOT/industryset/build/peeps_industries.grf" "$ROOT/houseset/build/peeps_houses.grf" "$ROOT/shipset/build/peeps_ships.grf"; do
	[ -f "$grf" ] || { echo "$grf is missing: run make in its set" >&2; exit 1; }
	cp "$grf" "$W/newgrf/"
done
binary=$(game_binary "$W")
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/SandDredge" "$W/ai/"
PYTHONPATH="$TOOLS" python3 "$here/../fishcrews/sea_map.py" --open "$W/sea_map.png"
cat > "$W/test.cfg" <<CFG
[game_creation]
map_x = 8
map_y = 8
landscape = temperate
starting_year = 2020
amount_of_rivers = 0
heightmap_height = 15
custom_town_number = 1
[construction]
raw_industry_construction = 1
[difficulty]
number_towns = 4
industry_density = 0
max_no_competitors = 0
competitor_speed = 4
vehicle_breakdowns = 0
infinite_money = true
[economy]
max_town_heightlevel = 2
day_length_factor = 76
multiple_industry_per_town = true
[vehicle]
never_expire_vehicles = true
[order]
no_servicing_if_no_breakdowns = true
[gui]
autosave_interval = 0
[newgrf]
peeps_industries.grf =
peeps_houses.grf =
peeps_ships.grf =
CFG
# Ships are under test: `peeps_drivers waive` lets them leave without crews, as the docks have no homes in reach.
# Crews are under test, not depth: all water is 20 m, or the shore's shallows refuse the banks, which need 7 m.
{
	echo "peeps_drivers waive"
	echo "peeps_shipdepth set 0 0 255 255 200"
	echo "start_ai SandDredge"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"
crews=$(printf 'peeps_crew %s\n' $(seq 0 31))
month_scripts "$W/scripts" "$months" "$(printf 'getdate\npeeps_check\ncheck_caches\n%s' "$crews")" $'save sanddredge\nquit'

(cd "$W" && exec timeout 1800 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/sea_map.png" -G "${SEED:-7}" -d script=5,misc=3 > run.log 2>&1) &
game=$!
kill_on_exit $game
status=0
wait $game || status=$?
KILL_ON_EXIT=
echo "sanddredge: game exit $status"
# A load checks each crew's counts, so the end save must load again, with every crew as saved.
if [ -s "$W/save/sanddredge.sav" ]; then
	{
		echo "script reload.txt"
		echo "getdate"
		echo "peeps_check"
		echo "$crews"
		echo "script"
	} > "$W/scripts/game_start.scr"
	(cd "$W" && exec timeout 600 "$binary" -x -c "$W/test.cfg" -g "$W/save/sanddredge.sav" -v null:ticks=10 -s null -m null > "$W/reload.log" 2>&1) &
	game=$!
	kill_on_exit $game
	reload_status=0
	wait $game || reload_status=$?
	KILL_ON_EXIT=
	echo "sanddredge: reload exit $reload_status"
fi
drop_binary "$W"
