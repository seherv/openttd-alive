#!/usr/bin/env bash
# Usage: run.sh <work dir> [months]. Builds both sets, plays a new 128x128 temperate map with the industry set and the
# store set headless. Two months before the end, the StoreTest AI founds stores of each type as a player and tries one
# far from every town. The script then loads the end save on the Xvfb :77 display (SHOT_DISPLAY picks another) for a
# giant screenshot, <work dir>/screenshot/end.png. Towns use the user's settings (1 city in 3, initial city size 10), so
# some start past the town step and are due town and city looks. The engine builds the stores each town is due.
# check.py judges the result.
set -euo pipefail
W=${1:?work dir}; months=${2:-12}
[ "$months" -ge 4 ] || { echo "run.sh: months must be 4 or more" >&2; exit 1; }
here=$(cd "$(dirname "$0")" && pwd)
# PEEPS_BINARY runs another build, whose folder holds its lang and baseset.
build=$(dirname "${PEEPS_BINARY:-$here/../../jgrpp/build/openttd}")
make -C "$here/.." --no-print-directory
make -C "$here/../../industryset" --no-print-directory
rm -rf "$W"; mkdir -p "$W/scripts" "$W/newgrf" "$W/ai"
echo "$months" > "$W/run.txt"
# A copy, so a jgrpp rebuild cannot swap the binary mid-run. Each is over 400 MB, so it goes when the script exits.
trap 'rm -f "$W/openttd"' EXIT
cp "$build/openttd" "$W/"
cp -r "$build/lang" "$build/baseset" "$W/"
cp "$build"/ai/compat_*.nut "$W/ai/"
cp -r "$here/StoreTest" "$W/ai/"
cp "$here/../../industryset/build/peeps_industries.grf" "$here/../build/peeps_houses.grf" "$W/newgrf/"
# peeps_stores lists each town's stores, and the screenshot run adds the grey recolour map.
export PEEPS_TEST=1
cat > "$W/test.cfg" <<CFG
[game_creation]
map_x = 7
map_y = 7
landscape = temperate
starting_year = 1960
[difficulty]
number_towns = 2
industry_density = 1
max_no_competitors = 0
max_loan = 500000000
terrain_type = 0
quantity_sea_lakes = 1
[economy]
day_length_factor = 1
town_growth_rate = 4
larger_towns = 3
initial_city_size = 10
[gui]
autosave_interval = 0
[script]
script_max_opcode_till_suspend = 250000
[newgrf]
peeps_industries.grf =
peeps_houses.grf =
CFG
printf 'start_ai StoreTest found_month=%s\nschedule on-next-calendar-month scripts/m1.scr\n' $((months - 2)) > "$W/scripts/game_start.scr"
for k in $(seq 1 $((months - 1))); do echo "schedule on-next-calendar-month scripts/m$((k + 1)).scr" > "$W/scripts/m$k.scr"; done
# The stores after the first monthly step, which runs after m1.scr in its tick.
printf 'script m2.txt\npeeps_stores all\nscript\nschedule on-next-calendar-month scripts/m3.scr\n' > "$W/scripts/m2.scr"
printf 'script end.txt\npeeps_stores all\npeeps_check\nscript\nsave end\nquit\n' > "$W/scripts/m$months.scr"
(cd "$W" && timeout 1200 ./openttd -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g -G 42 -d script=5,grf=1 > run.log 2>&1)
grep STORETEST "$W/run.log" | grep -v -e 'STORETEST tile ' -e 'STORETEST town ' | sed 's/.*STORETEST //'

# The screenshot is taken on load, before any AI the game puts in StoreTest's place can build. shot.txt holds the
# stores as the screenshot draws them, grey or not, and the recolour map that greys them.
rm -r "$W/ai/StoreTest"
printf 'script shot.txt\npeeps_stores all\npeeps_recolour 804\nscript\nscreenshot giant end\nquit\n' > "$W/scripts/game_start.scr"
(cd "$W" && DISPLAY=${SHOT_DISPLAY:-:77} timeout 300 ./openttd -x -c "$W/test.cfg" -v sdl -r 1280x800 -b 8bpp-optimized -s null -m null -g save/end.sav > shot.log 2>&1)
ls "$W/screenshot"
