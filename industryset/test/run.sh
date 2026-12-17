#!/usr/bin/env bash
# Usage: run.sh <work dir> [months]. Builds the set, plays a new 128x128 temperate map with it and the IndTest AI
# headless, then loads the end save on the Xvfb :77 display (SHOT_DISPLAY picks another) for a giant screenshot,
# <work dir>/screenshot/end.png.
# The null video driver never runs queued screenshots, hence the second run. check.py judges the result. PEEPS_BINARY
# picks the game, else jgrpp/build's.
# Day length 28 as in the standing tests: industries make their amount a peep day, which at day length 1 is 7 months.
set -euo pipefail
W=${1:?work dir}; months=${2:-4}
here=$(cd "$(dirname "$0")" && pwd)
build=$(dirname "${PEEPS_BINARY:-$here/../../jgrpp/build/openttd}")
make -C "$here/.." --no-print-directory
rm -rf "$W"; mkdir -p "$W/scripts" "$W/newgrf" "$W/ai"
# A copy, so a jgrpp rebuild cannot swap the binary mid-run. Each is over 400 MB, so it goes when the script exits.
trap 'rm -f "$W/openttd"' EXIT
cp "$build/openttd" "$W/"
cp -r "$build/lang" "$build/baseset" "$W/"
cp "$build"/ai/compat_*.nut "$W/ai/"
cp -r "$here/IndTest" "$W/ai/"
cp "$here/../build/peeps_industries.grf" "$W/newgrf/"
cat > "$W/test.cfg" <<CFG
[game_creation]
map_x = 7
map_y = 7
landscape = temperate
starting_year = 1960
[difficulty]
number_towns = 1
industry_density = 4
max_no_competitors = 0
max_loan = 500000000
terrain_type = 0
quantity_sea_lakes = 1
[construction]
raw_industry_construction = 1
[economy]
multiple_industry_per_town = true
day_length_factor = 28
[gui]
autosave_interval = 0
[newgrf]
peeps_industries.grf =
CFG
printf 'script console.log\nstart_ai IndTest\nschedule on-next-calendar-month scripts/m1.scr\n' > "$W/scripts/game_start.scr"
for k in $(seq 1 $((months - 1))); do echo "schedule on-next-calendar-month scripts/m$((k + 1)).scr" > "$W/scripts/m$k.scr"; done
printf 'save end\nquit\n' > "$W/scripts/m$months.scr"
(cd "$W" && timeout 600 ./openttd -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g -G 42 -d script=5 > run.log 2>&1)
grep INDTEST "$W/run.log" | sed 's/.*INDTEST //'

# The screenshot is taken on load, before any AI the game puts in IndTest's place can build.
rm -r "$W/ai/IndTest"
printf 'screenshot giant end\nquit\n' > "$W/scripts/game_start.scr"
(cd "$W" && DISPLAY=${SHOT_DISPLAY:-:77} timeout 300 ./openttd -x -c "$W/test.cfg" -v sdl -r 1280x800 -b 8bpp-optimized -s null -m null -g save/end.sav > shot.log 2>&1)
ls "$W/screenshot"
