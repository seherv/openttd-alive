#!/usr/bin/env bash
# Usage: run.sh <work dir> [months]. Plays the quay scene (quay_map.py) from 2020 at day length 1 with the ship set
# and the QuayPace AI headless, breakdowns off. Month 1 builds, as the AI's company, a 6-tile sea quay (station
# Q), a pier, the far quay (station D), quays on a canal (one joined to Q) and on a river. Ships of 1, 2 and 3 tiles
# full-load at Q and the pier, so they hold their stretches until a waiter makes them yield. Month 3 removes the pier's
# tip under its ships and month 4 builds it back. The south shore holds a station per edge case (QuayPace ROUTES), and
# month 3 builds a rival pier beside a busy quay's tanker at anchor. The basin station (7) joins a sea quay whose water
# a rival dock takes to a quay on a canal basin no sea ship reaches. check.py reads the engine's berth log. The end save
# is save/quays.sav. The terminal stations (11 to 13) test terminal pieces: two tankers at T, one before its tank farm,
# a bulk ship before silos and cranes at B whose silos month 3 removes mid-load, and a ferry at P's pier with a
# passenger terminal at its root. Month 4 removes the far quay tile under its cranes and builds it back, and in
# terms.txt tries pieces the game must refuse, the last across T and a 1-tile quay built beside it as a new station.
# Month 3 builds M last, so the anchor case's spots stay put. M is a 6-tile quay with a tank farm behind its middle
# 2 tiles, where a tanker loads and a bulk ship waits for coal beside it. PEEPS_BINARY picks a frozen game, else it
# freezes the live build.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
months=${2:-5}
# M's oil comes on May 1, so a shorter run fails check.py at M with no fault in the game.
(( months >= 5 )) || { echo "quays: run at least 5 months, M's oil comes on May 1" >&2; exit 2; }

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf"
cp "$ROOT/shipset/build/peeps_ships.grf" "$W/newgrf/"
binary=$(game_binary "$W")
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/QuayPace" "$W/ai/"
PYTHONPATH="$TOOLS" python3 "$here/quay_map.py" "$W/quay_map.png"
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
max_no_competitors = 0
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
# Company 1 is the AI's, as a headless game has no human one. start_ai makes it only after the start script, so month 1
# builds the pieces and the AI waits for them. Station numbers follow build order: Q is 0.
# Berths are under test, not depth: all water is 20 m, or the shore's shallows keep the big ships off their quays.
{
	echo "peeps_drivers waive"
	echo "peeps_shipdepth set 0 0 255 255 200"
	echo "start_ai QuayPace"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"
steps='1 script build.txt
1 peeps_quay 1 quay 30 19 35 19
1 peeps_quay 1 pier 50 19 50 22 se
1 peeps_quay 1 quay 65 19 72 19
1 peeps_quay 1 quay 25 60 26 60 nw
1 peeps_quay 1 quay 40 60 40 60 nw
1 peeps_quay 1 quay 70 60 71 60 nw
1 peeps_quay 1 quay 55 60 56 60 nw
1 peeps_quay 1 quay 85 60 85 60 nw
1 peeps_airport 1 water canal 30 9 60 10
1 peeps_airport 1 water canal 78 68 86 69
1 peeps_quay 1 quay 80 67 83 67 auto 7
1 peeps_airport 1 water river 30 3 60 4
1 peeps_quay 1 quay 35 8 38 8 auto 0
1 peeps_quay 1 quay 55 8 58 8
1 peeps_quay 1 quay 35 2 38 2
1 peeps_quay 1 quay 55 2 58 2
1 peeps_quay 1 quay 79 19 82 19 auto new
1 peeps_quay 1 quay 84 19 86 19 auto new
1 peeps_quay 1 pier 40 19 40 22 se new
1 peeps_quay 1 tanks 79 18 80 18
1 peeps_quay 1 silos 84 18 85 18
1 peeps_quay 1 cranes 86 18 86 18
1 peeps_quay 1 terminal 40 18 40 18
1 peeps_quay 1 cranes 71 18 72 18
1 script
2 peeps_waiting 11 OIL_ 20000
2 peeps_waiting 12 COAL 40
2 peeps_waiting 13 PASS 5000
1 script piers.txt
1 peeps_quay 1 pier 91 44 88 44 ne
1 peeps_quay 1 pier 90 44 87 44 ne
1 peeps_quay 1 pier 33 61 33 57 nw
1 peeps_quay 1 pier 33 60 33 57 nw
1 script
3 peeps_quay 1 remove pier 50 22 50 22
3 script slice.txt
3 peeps_quay 1 remove silos 84 18 85 18
3 script
3 peeps_waiting 12 COAL 20000
3 peeps_waiting 11 OIL_ 20000
3 script anchor.txt
3 peeps_quay 1 pier 54 58 54 58 se
3 peeps_quay ships
3 script
3 peeps_quay 1 quay 54 19 59 19 auto new
3 peeps_quay 1 tanks 56 18 57 18
4 peeps_waiting Middle OIL_ 60
4 peeps_quay 1 pier 50 22 50 22 se
4 peeps_quay 1 remove quay 72 19 72 19
4 peeps_quay 1 quay 72 19 72 19 auto 2
4 peeps_quay 1 quay 83 19 83 19 auto adjacent
4 script terms.txt
4 peeps_quay 1 cranes 39 19 39 19
4 peeps_quay 1 cranes 39 20 39 20
4 peeps_quay 1 cranes 64 18 64 18
4 peeps_quay 1 cranes 64 19 64 19
4 peeps_quay 1 cranes 82 18 83 18
4 script'
month_scripts "$W/scripts" "$months" $'getdate\ncheck_caches\npeeps_quay ships' $'save quays\nquit' "$steps"

(cd "$W" && exec timeout 1800 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/quay_map.png" -G "${SEED:-7}" -d script=5,misc=3 > run.log 2>&1) &
game=$!
kill_on_exit $game
status=0
wait $game || status=$?
KILL_ON_EXIT=
drop_binary "$W"
echo "quays: game exit $status"
