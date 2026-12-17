#!/usr/bin/env bash
# Usage: drive.sh <work dir> <binary>. Runs buses for MONTHS (4) over every kind of ramp the ramp tool builds (drive.py),
# headless on the flat 512x512 scene map, and saves save/drive.sav for ui_shot.sh. Fails when a ramp is refused or a bus does
# not get round its interchanges twice.
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai"
copy_grfs "$W"
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/RampDrive" "$W/ai/"
scene_map "$W/scene_map.png" --size 512
cat > "$W/test.cfg" <<CFG
[game_creation]
map_x = 9
map_y = 9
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
terraform_frame_burst = 32768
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
CFG
# The console commands build as the first company, RampDrive's. Roads are under test, so buses leave without drivers.
printf 'peeps_drivers waive\nstart_ai RampDrive\nschedule on-next-calendar-month scripts/m1.scr\n' > "$W/scripts/game_start.scr"
python3 "$here/drive.py" write "$W"
months=${MONTHS:-4}
echo "schedule on-next-calendar-month scripts/m2.scr" >> "$W/scripts/m1.scr"
for ((m = 2; m < months; m++)); do echo "schedule on-next-calendar-month scripts/m$((m + 1)).scr" > "$W/scripts/m$m.scr"; done
printf 'script end.txt\ncheck_caches\npeeps_check\nscript\nsave drive\nquit\n' > "$W/scripts/m$months.scr"

(cd "$W" && exec timeout 900 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-5}" -d script=5 > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=
[ -f "$W/save/drive.sav" ] || { echo "drive: no save"; tail -5 "$W/run.log"; exit 1; }
python3 "$here/drive.py" check "$W"
