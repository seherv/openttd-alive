#!/usr/bin/env bash
# Usage: run.sh <work dir> [months]. Plays the tug scene on the quay map (tools/quays/quay_map.py) from 2020 at day
# length 1 with the ship set and the TugPace AI headless, breakdowns off. Month 1 builds, as the AI's company, sea quays
# on the north shore (E and T, with cranes whose booms reach over a moored ship), four on the south shore, one per
# break case, two on a canal whose depot the AI removes once its big ship is out, and two on a basin in the town's
# pocket. Every port but the pocket's runs one escort at once (peeps_tugs escorts 1), as no town staffs them. The
# pocket's ports run on the town's own pilots and tug crews, which a third run from the month 2 save checks.
# The AI breaks each break route's run once its big ship lies held (TugPace ROUTES). The last month saves, deletes the
# company as at a bankruptcy and lists what is left, then the run loads the save and plays on. check.py reads the
# engine's escort and berth log. save/tugs_m2.sav, from month 2 as the first escorts run, serves screenshots.
# PEEPS_BINARY picks a frozen game, else it freezes the live build.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
months=${2:-3}

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf"
cp "$ROOT/shipset/build/peeps_ships.grf" "$W/newgrf/"
binary=$(game_binary "$W")
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/TugPace" "$here/TugIdle" "$W/ai/"
PYTHONPATH="$TOOLS" python3 "$TOOLS/quays/quay_map.py" "$W/quay_map.png"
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
enable_build_river = true
[difficulty]
number_towns = 4
industry_density = 0
max_no_competitors = 2
competitor_speed = 4
vehicle_breakdowns = 0
infinite_money = true
[economy]
max_town_heightlevel = 2
day_length_factor = 1
[vehicle]
never_expire_vehicles = true
max_ships = 500
[order]
no_servicing_if_no_breakdowns = true
[gui]
autosave_interval = 0
[newgrf]
peeps_ships.grf =
CFG
# Company 1 is the AI's, as a headless game has no human one, and company 2 an idle AI's, since the last company left
# cannot be deleted. Station numbers follow build order: E is 0.
{
	echo "peeps_drivers waive"
	echo "peeps_tugs escorts 1 0 1 2 3 4 5 6 7"
	echo "start_ai TugPace"
	echo "start_ai TugIdle"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"
# Escorts are under test, not depth: once the canals are dug, all water is 20 m, or a big ship never leaves the 4 m
# canal's depot.
steps='1 script build.txt
1 peeps_quay 1 quay 30 19 35 19
1 peeps_quay 1 cranes 32 18 33 18
1 peeps_quay 1 quay 50 19 55 19
1 peeps_quay 1 cranes 51 18 53 18
1 peeps_quay 1 quay 24 60 26 60 nw
1 peeps_quay 1 quay 34 60 36 60 nw
1 peeps_quay 1 quay 44 60 46 60 nw
1 peeps_quay 1 quay 60 60 62 60 nw
1 peeps_airport 1 water canal 30 9 60 10
1 peeps_quay 1 quay 35 8 38 8
1 peeps_quay 1 quay 55 8 58 8
1 peeps_airport 1 water canal 227 224 242 233
1 peeps_quay 1 quay 229 234 232 234
1 peeps_quay 1 quay 236 234 239 234
1 peeps_shipdepth set 0 0 255 255 200
1 script
2 save tugs_m2'
last=$'script end.txt\npeeps_tugs\nsave tugs\npeeps_airport bankrupt 1\npeeps_tugs\nscript\nquit'
month_scripts "$W/scripts" "$months" $'getdate\ncheck_caches\npeeps_tugs\npeeps_stations' "$last" "$steps"

(cd "$W" && exec timeout 1800 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/quay_map.png" -G "${SEED:-7}" -d script=5,misc=3 > run.log 2>&1) &
game=$!
kill_on_exit $game
status=0
wait $game || status=$?
KILL_ON_EXIT=
echo "tugs: game exit $status"

# The saved escorts load and play on: listed at the load, then a month on.
if [ -s "$W/save/tugs.sav" ]; then
	printf 'script reload.txt\ngetdate\npeeps_tugs\nscript\nschedule on-next-calendar-month scripts/reload.scr\n' > "$W/scripts/game_start.scr"
	printf 'script reload2.txt\ngetdate\ncheck_caches\npeeps_tugs\nscript\nquit\n' > "$W/scripts/reload.scr"
	(cd "$W" && exec timeout 600 "$binary" -x -c "$W/test.cfg" -g "$W/save/tugs.sav" -v null:until_exit -s null -m null -d misc=3 > "$W/reload.log" 2>&1) &
	game=$!
	kill_on_exit $game
	reload_status=0
	wait $game || reload_status=$?
	KILL_ON_EXIT=
	echo "tugs: reload exit $reload_status"
fi
# The town's staff first come in on peep day 1, past a month at day length 1, so the month 2 save plays on to day 2.
if [ -s "$W/save/tugs_m2.sav" ]; then
	printf 'peeps_tugs escorts 1 0 1 2 3 4 5 6 7\npeeps_at 2 15:00 "quit"\n' > "$W/scripts/game_start.scr"
	(cd "$W" && exec timeout 900 "$binary" -x -c "$W/test.cfg" -g "$W/save/tugs_m2.sav" -v null:until_exit -s null -m null -d misc=3 > "$W/staffed.log" 2>&1) &
	game=$!
	kill_on_exit $game
	staffed_status=0
	wait $game || staffed_status=$?
	KILL_ON_EXIT=
	echo "tugs: staffed exit $staffed_status"
fi
drop_binary "$W"
