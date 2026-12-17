#!/usr/bin/env bash
# Usage: run_grow.sh <name> <grf path or empty> <years>
set -euo pipefail
# For copy_ais and PEEPS_TEST, which the census commands need.
source "$(dirname "$0")/../testlib.sh"
W="${TOWNSET_WORK:?set TOWNSET_WORK to a work dir holding content_download/newgrf}"
name=${1:?usage: run_grow.sh <name> <grf path or empty> <years>}; grf=${2:-}; years=${3:-20}
bin="${PEEPS_BINARY:-$ROOT/jgrpp/build/openttd}"
D=$W/$name
fresh_dir "$D"
mkdir -p "$D/scripts" "$D/save" "$D/content_download"
copy_ais "$D"
mkdir -p "$D/content_download/newgrf" && cp "$W"/content_download/newgrf/*.tar "$D/content_download/newgrf/"
cat > "$D/test.cfg" <<CFG
[game_creation]
map_x = 9
map_y = 9
landscape = temperate
starting_year = 1950
[difficulty]
number_towns = 3
number_industries = 2
max_no_competitors = 0
infinite_money = true
[economy]
day_length_factor = 1
larger_towns = 2
town_growth_rate = 4
initial_city_size = 3
[gui]
autosave = off
autosave_interval = 0
[newgrf]
$grf
CFG
months=$((years * 12))
printf 'start_ai PeepsAI role=0\nstart_ai PeepsAI role=1\nstart_ai PeepsAI role=2\nscript census0.log\npeeps_houses\nscript\nschedule on-next-calendar-month scripts/m1.scr\n' > "$D/scripts/game_start.scr"
for k in $(seq 1 $((months - 1))); do echo "schedule on-next-calendar-month scripts/m$((k + 1)).scr" > "$D/scripts/m$k.scr"; done
printf 'script census1.log\npeeps_houses\ncompanies\nscript\nsave end\nquit\n' > "$D/scripts/m$months.scr"
start=$(date +%s)
(cd "$D" && nice "$bin" -x -c "$D/test.cfg" -v null:until_exit -s null -m null -g -G 42 > run.log 2>&1)
echo "$name: $(( $(date +%s) - start )) s"
