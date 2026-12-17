#!/usr/bin/env bash
# Usage: cobbles.sh <work dir> <binary>. Lays diagonal roads in an old centre (DESIGN.md Old centre cobbles, Diagonal
# roads step 5e) on the flat scene map, paved, and saves save/cobbles.sav paused for bend_shots.sh (SHOT_SAVE=cobbles):
# a run bent into X straights at both ends (bend_x), a run bent into Y straights (bend_y), a run with a side street
# ending on it (side), the same lit (lit), and a run leaving the centre across its east edge (edge). On the edges: a run
# whose dead end is the last tile in (open, 44,50), a junction tile just out with its side street in (out, 56,43), and
# a junction tile just in with its side street out (in, 72,76), and a run whose last piece in spreads into a straight
# outside (spread, 76,52), and two runs out across the west edge with a sloped piece on the edge tile, its bare corner
# up (slope_up, 44,60) and down (slope_down, 44,64). On the north edge: a V whose joint meets a run from outside
# (v, 64,44), a pair (pair, 74,43), a run ending square at a crossroads outside (square, 48,44) and a lit straight
# (lit_straight, 56,44); a lone piece's stock corner on the west edge (corner, 44,56); the in junction lit (lit_in).
# The no-trucks signs' scenes: a diagonal T on the west edge (t, 44,46), a stock X straight in across the east edge
# (sx, 76,46) and a Y one across the south edge (sy, 66,76), a straight bent into a run outside (bent, 76,51) and a
# lit mixed junction whose arm holds on the tile out (litm, 76,58).
# Town 0 holds the trucks rule, for the no-trucks signs. Its centre is 60,60
# with radius 16, so tiles 44 to 76 each way. JunctionShow runs a bus between each pair of the lit junction's arms, and
# a month on save/cobbles_lit.sav catches them waiting at its lines.
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai"
copy_grfs "$W"
cp -r "$(dirname "$0")/JunctionShow" "$W/ai/"
cat > "$W/ai/JunctionShow/scene.nut" <<'NUT'
READY <- [62, 75];
BLOCKS <- [
	{name = "lit", arms = [[[62, 74], [62, 73]], [[68, 66], [67, 66]], [[56, 73], [57, 73]]]},
];
JOIN <- [[200, 200], [202, 200]];
JOINTS <- [];
BENDS <- [];
STUCK_TICKS <- 2000;
NUT
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
scene_map "$W/scene_map.png"
cat > "$W/test.cfg" <<CFG
[game_creation]
map_x = 8
map_y = 8
landscape = temperate
starting_year = 2020
amount_of_rivers = 0
heightmap_height = 15
custom_town_number = 1
tree_placer = 0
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
printf 'start_ai JunctionShow\npeeps_drivers waive\nschedule on-next-calendar-month scripts/m1.scr\n' > "$W/scripts/game_start.scr"
cat > "$W/scripts/m1.scr" <<'SCR'
script m1.txt
peeps_council centre 0 60 60 16
peeps_diagroad build 60 48 52 55 upper
peeps_motorway try road 60 48 63 48
peeps_motorway try road 52 55 49 55
peeps_diagroad build 66 56 73 50 lower
peeps_motorway try road 66 56 66 59
peeps_motorway try road 73 50 73 47
peeps_diagroad build 54 66 46 73 upper
peeps_motorway try road 50 70 50 75
peeps_diagroad build 66 66 58 73 upper
peeps_motorway try road 62 70 62 75
peeps_motorway try road 66 66 69 66
peeps_motorway try road 58 73 55 73
peeps_motorway try lights 62 70 62 70
peeps_diagroad build 81 60 71 69 upper
peeps_motorway try road 81 60 84 60
peeps_diagroad build 44 50 41 53 upper
peeps_diagroad build 60 39 52 46 upper
peeps_motorway try road 56 43 56 49
peeps_diagroad build 76 72 68 79 upper
peeps_motorway try road 72 76 72 82
peeps_diagroad build 77 52 70 58 upper
peeps_motorway try road 77 52 80 52
peeps_council raise 0 trucks
peeps_diagroad raise 44 60 s
peeps_diagroad build 46 58 41 63 upper
peeps_diagroad lower 44 64 s
peeps_diagroad build 46 62 41 67 upper
peeps_diagroad build 64 44 60 48 upper
peeps_diagroad build 64 44 68 48 left
peeps_diagroad build 64 43 68 39 lower
peeps_diagroad build 74 42 70 46 upper
peeps_diagroad build 74 42 70 46 lower
peeps_diagroad build 44 56 44 56 upper
peeps_motorway try road 43 56 40 56
peeps_motorway try road 44 55 44 52
peeps_diagroad build 48 44 50 46 left
peeps_motorway try road 46 43 50 43
peeps_motorway try road 48 40 48 43
peeps_motorway try lights 56 44 56 44
peeps_motorway try lights 72 76 72 76
peeps_diagroad build 45 45 41 49 upper
peeps_diagroad build 44 46 48 50 left
peeps_diagroad build 81 47 77 51 upper
peeps_motorway try road 76 51 73 51
peeps_diagroad build 80 55 74 61 upper
peeps_motorway try road 76 58 76 55
peeps_motorway try lights 76 58 76 58
peeps_motorway try road 66 73 66 80
peeps_motorway try road 73 46 80 46
peeps_diagroad info 44 46
peeps_diagroad info 76 51
peeps_diagroad info 76 58
peeps_diagroad info 64 43
peeps_diagroad info 44 60
peeps_diagroad info 44 64
peeps_diagroad info 64 44
peeps_diagroad info 44 56
peeps_diagroad ends 48 44
peeps_diagroad info 74 43
peeps_diagroad info 72 76
peeps_diagroad look 36 34 86 84 lights
peeps_diagroad ends 60 48
peeps_diagroad ends 66 56
peeps_diagroad ends 50 70
peeps_diagroad ends 62 70
peeps_council 0
script
save cobbles
schedule on-next-calendar-month scripts/m2.scr
SCR
cat > "$W/scripts/m2.scr" <<'SCR'
peeps_council centre 0 60 60 16
peeps_diagroad look 36 34 86 84 lights
save cobbles_lit
quit
SCR

(cd "$W" && exec timeout 600 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-5}" > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=
[ -f "$W/save/cobbles_lit.sav" ] || { echo "cobbles: no save, see $W/run.log"; exit 1; }
grep -h "refused\|rror" "$W/m1.txt" | sed 's/^/cobbles: /' || true
grep -h "JNCT .*fail" "$W/run.log" | sed 's/^/cobbles: /' || true
echo "cobbles: save/cobbles.sav save/cobbles_lit.sav"
