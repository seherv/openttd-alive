#!/usr/bin/env bash
# Usage: run.sh <work dir> [months] [roles]. Plays a new 512 map from 2020 at day length 76 with infinite money, all the project's
# sets and ITL Houses, and a PeepsAI company for each role in the comma list (0 city, 1 link, 2 freight), headless. Each month logs
# getdate, peeps_info and companies to m<N>.txt, and ai.log keeps the AI's own lines (PEEPSAI) on what it built and each
# upkeep round. The end save is save/peepsai.sav.
# Env: SEED (default 7). STEPS adds month steps as "<month> <console line>" lines, such as "2 peeps_clear 1 40 60" to
# take a stop away. START adds console lines to game start, such as 'peeps_at 0 01:00 "save mid"' for a save while the
# plan builds. LOAD=<save> plays that save instead of a new map, and its AI resumes from the save.
# AI_SETTINGS adds AI settings to start_ai, such as "towns=20".
# PEEPS_BINARY picks a frozen game, else it freezes the live build. Either needs AILine. Exits with the game's status.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
months=${2:-4}
IFS=, read -ra roles <<< "${3:-0}"
load=${LOAD:+$(realpath "$LOAD")}
if [[ -n "$load" && "$load" == "$W"/* ]]; then
	echo "LOAD $load sits in the work dir, which the run wipes" >&2
	exit 1
fi

sets=(industryset houseset roadset vehicleset trainset shipset aircraftset)
for set in "${sets[@]}"; do
	make -s -C "$ROOT/$set" > /dev/null
done

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf"
for set in "${sets[@]}"; do
	cp "$ROOT/$set"/build/*.grf "$W/newgrf/"
done
binary=$(game_binary "$W")
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/PeepsAI" "$here/library" "$W/ai/"
cat > "$W/test.cfg" <<'CFG'
[game_creation]
map_x = 9
map_y = 9
landscape = temperate
starting_year = 2020
[difficulty]
max_no_competitors = 0
infinite_money = true
[economy]
day_length_factor = 76
[linkgraph]
distribution_pax = 2
distribution_mail = 1
distribution_armoured = 1
distribution_default = 1
recalc_interval = 4
recalc_time = 16
[vehicle]
max_roadveh = 5000
[gui]
autosave = off
autosave_interval = 0
[newgrf]
54540301-itl_houses-2.3.tar/itl_houses-2.3/itl_houses.grf =
peeps_industries.grf =
peeps_houses.grf =
peeps_roads.grf =
peeps_road_vehicles.grf =
peeps_trains.grf =
peeps_ships.grf =
peeps_aircraft.grf =
CFG
{
	if [ -z "$load" ]; then
		for role in "${roles[@]}"; do
			echo "start_ai PeepsAI role=$role${AI_SETTINGS:+,$AI_SETTINGS}"
		done
	fi
	[ -n "${START:-}" ] && printf '%s\n' "$START"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"
month_scripts "$W/scripts" "$months" $'getdate\npeeps_info\ncompanies' $'save peepsai\nquit' "${STEPS:-}"

game_args=(-g)
[ -n "$load" ] && game_args=(-g "$load")
(cd "$W" && exec timeout $((600 * months + 300)) "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null "${game_args[@]}" -G "${SEED:-7}" -d script=5 > run.log 2>&1) &
game=$!
kill_on_exit $game
status=0
wait $game || status=$?
KILL_ON_EXIT=
drop_binary "$W"
grep -a 'PEEPSAI' "$W/run.log" > "$W/ai.log" || true
echo "peepsai: game exit $status, $(grep -c 'PEEPSAI' "$W/ai.log") AI lines, $(grep -c -a -i 'script error\|your script made an error' "$W/run.log") script errors"
exit "$status"
