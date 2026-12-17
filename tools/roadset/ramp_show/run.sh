#!/usr/bin/env bash
# Usage: run.sh <work dir> <binary>. Builds every case of the ramp tool (rows.py, docs/ui/ramp-tool.md Blueprint)
# headless on the flat 512x512 scene map (testlib.sh scene_map) and saves save/ramps.sav for ui_shot.sh. Fails when a case
# comes out otherwise than its row says, when a trial leaves the map changed or when a build differs from its trial.
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai"
copy_grfs "$W"
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/../diagonal_show/BendsIdle" "$W/ai/"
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
# The console commands build as the first company, which an idle AI founds.
printf 'start_ai BendsIdle\nschedule on-next-calendar-month scripts/m1.scr\n' > "$W/scripts/game_start.scr"
python3 "$here/rows.py" script "$W/scripts/m1.scr"
printf 'save ramps\nquit\n' >> "$W/scripts/m1.scr"

(cd "$W" && exec timeout 600 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-5}" > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=
[ -f "$W/save/ramps.sav" ] || { echo "ramps: no save"; tail -5 "$W/run.log"; exit 1; }
python3 "$here/rows.py" check "$W/m1.txt"
