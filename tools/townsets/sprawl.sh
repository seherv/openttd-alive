#!/usr/bin/env bash
# Usage: sprawl.sh <name> <binary> <growth percent | years:N>. Founds ITL towns, then either grows each twice by that share of its houses and waits three months for building to finish,
# or lets them grow on their own for N years. Saves the founded map as save/start.sav, censuses and shoots the 5 largest towns, or the town
# IDs in SPRAWL_SHOT_TOWNS, on SPRAWL_DISPLAY (default :77). SPRAWL_SAVE loads that save instead of founding a new map, so two builds grow
# the same towns. SPRAWL_ECONOMY and SPRAWL_CREATION add lines to the [economy] and [game_creation] sections. SPRAWL_START adds console commands
# at game start. SPRAWL_MONTHLY adds them at the top of each month of a years run. Peeps move in on the first tick and set every founding size then,
# so SPRAWL_MONTHLY starts at the first month. SPRAWL_GRFS names more NewGRF files to load after ITL Houses.
set -euo pipefail
# For fresh_dir and PEEPS_TEST, which the census commands need.
source "$(dirname "$0")/../testlib.sh"
W="${TOWNSET_WORK:?set TOWNSET_WORK to a work dir holding content_download/newgrf}"
O="${SPRAWL_OUT:?set SPRAWL_OUT to an output dir}"
name=${1:?usage: sprawl.sh <name> <binary> <growth percent | years:N>}; bin=$2; grow=${3:-100}
D=$O/$name
fresh_dir "$D"
mkdir -p "$D/scripts" "$D/save" "$D/content_download/newgrf" "$D/newgrf"
cp "$W"/content_download/newgrf/*.tar "$D/content_download/newgrf/"
grf_lines=""
for grf in ${SPRAWL_GRFS:-}; do
	cp "$grf" "$D/newgrf/"
	grf_lines+="$(basename "$grf") ="$'\n'
done
cat > "$D/test.cfg" <<CFG
[game_creation]
map_x = 9
map_y = 9
landscape = temperate
starting_year = 1950
${SPRAWL_CREATION:-}
[difficulty]
number_towns = 2
number_industries = 2
max_no_competitors = 0
[economy]
day_length_factor = 1
larger_towns = 4
town_growth_rate = 4
initial_city_size = 3
${SPRAWL_ECONOMY:-}
[gui]
autosave = off
autosave_interval = 0
[newgrf]
54540301-itl_houses-2.3.tar/itl_houses-2.3/itl_houses.grf =
${grf_lines}
CFG
if [[ $grow == years:* ]]; then
	months=$(( ${grow#years:} * 12 ))
	{ [[ -n ${SPRAWL_START:-} ]] && echo "$SPRAWL_START"; printf 'save start\nscript census0.log\npeeps_sprawl\nscript\nschedule on-next-calendar-month scripts/m1.scr\n'; } > "$D/scripts/game_start.scr"
	for k in $(seq 1 $((months - 1))); do
		{ [[ -n ${SPRAWL_MONTHLY:-} ]] && echo "$SPRAWL_MONTHLY"; echo "schedule on-next-calendar-month scripts/m$((k + 1)).scr"; } > "$D/scripts/m$k.scr"
	done
	printf 'script census1.log\npeeps_sprawl\npeeps_info\nscript\nsave end\nquit\n' > "$D/scripts/m$months.scr"
else
	printf 'save start\nscript census0.log\npeeps_sprawl\npeeps_grow %s\npeeps_grow %s\nscript\nschedule on-next-calendar-month scripts/m1.scr\n' "$grow" "$grow" > "$D/scripts/game_start.scr"
	printf 'schedule on-next-calendar-month scripts/m2.scr\n' > "$D/scripts/m1.scr"
	printf 'schedule on-next-calendar-month scripts/m3.scr\n' > "$D/scripts/m2.scr"
	printf 'script census1.log\npeeps_sprawl\nscript\nsave end\nquit\n' > "$D/scripts/m3.scr"
fi
start=$(date +%s)
if [[ -n ${SPRAWL_SAVE:-} ]]; then
	world=("$(realpath "$SPRAWL_SAVE")")
else
	world=(-G 42)
fi
(cd "$D" && nice "$bin" -x -c "$D/test.cfg" -v null:until_exit -s null -m null -g "${world[@]}" > run.log 2>&1)
echo "$name: $(( $(date +%s) - start )) s"
{
	if [[ -n ${SPRAWL_SHOT_TOWNS:-} ]]; then
		shots=$(for id in $SPRAWL_SHOT_TOWNS; do grep "^town,$id," "$D/census1.log"; done)
	else
		shots=$(grep "^town," "$D/census1.log" | sort -t, -k3,3 -n -r | head -n 5)
	fi
	for t in $(awk -F, '{print $2":"$12":"$13}' <<< "$shots"); do
		IFS=: read -r id x y <<< "$t"
		printf 'peeps_shot %s %s %s_town%s\n' "$x" "$y" "$name" "$id"
	done
	echo quit
} > "$D/scripts/game_start.scr"
(cd "$D" && DISPLAY=${SPRAWL_DISPLAY:-:77} timeout -k 10 300 "$bin" -x -c "$D/test.cfg" -v sdl -r 1920x1200 -b 32bpp-optimized -s null -m null -g "$D/save/end.sav" > shot_run.log 2>&1) || true
ls "$D/screenshot" 2>/dev/null || true
