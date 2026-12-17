#!/usr/bin/env bash
# Usage: run.sh <work dir> <binary>. Plays the flat 256x256 scene map (testlib.sh scene_map) headless for 4 months.
# The console lays each motorway side by hand: an L with a bend, a tunnel and a bridge a side, the sides parting round
# a gap and a slip that splits off one side and merges into the other, and a gantry waypoint on each axis. MotorwayShow
# joins ordinary roads at two ramps a side, a road bridged over and loops at both ends, and runs buses ramp to ramp,
# one line to a stop off the slip, and one bus a gantry ordered through it. A test patch below checks each refusal,
# merges, splits and removal. Below it, two loops of parted sides with a road in the row between them: the continental
# one joins that road from the fast lane and has a fast-lane split and merge. The wrong-hand one joins it from the
# kerb. Both have buses through each junction. Then a tunnel per axis with the refusals round their mouths.
# Prints the motorway lines, saves save/motorway.sav. SCENE_X=-1 only finds a clear area on the map and prints it.
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")
# Clear of the town's corner of the scene map.
X=${SCENE_X:-48}
Y=${SCENE_Y:-136}

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf"
for grf in "$ROOT/industryset/build/peeps_industries.grf" "$ROOT/vehicleset/build/peeps_road_vehicles.grf" "$ROOT/roadset/build/peeps_roads.grf"; do
	cp "$grf" "$W/newgrf/"
done
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/MotorwayShow" "$W/ai/"
printf 'SCENE_X <- %d;\nSCENE_Y <- %d;\n' "$X" "$Y" > "$W/ai/MotorwayShow/scene.nut"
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
[difficulty]
number_towns = 4
industry_density = 0
max_no_competitors = 0
competitor_speed = 4
infinite_money = true
[economy]
max_town_heightlevel = 2
day_length_factor = 1
[vehicle]
never_expire_vehicles = true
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
# Roads are under test: `peeps_drivers waive` lets vehicles leave without drivers, as a depot can have no home in reach.
{
	echo "peeps_drivers waive"
	echo "start_ai MotorwayShow"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"

# The scene, each side laid by hand: tunnels first so the drags run through them, side A along row Y and down column
# X + 25 over its bridge, side B up column X + 24 over its own bridge and back along row Y + 1, parting from A by row
# Y + 4 between X + 15 and X + 21, then the slip that splits off B there and merges back into it at X + 12, and the
# gantries, on A's row and B's column.
# The loops' rows: the continental A (+x), its middle row and B (-x), then the wrong-hand B' (-x), middle row and A' (+x).
la=$((Y + 46))
wa=$((Y + 53))
scene="peeps_motorway tunnel $((X + 3)) $Y
peeps_motorway tunnel $((X + 5)) $((Y + 1))
peeps_motorway $X $Y $((X + 25)) $Y
peeps_motorway $((X + 25)) $Y $((X + 25)) $((Y + 4))
peeps_motorway bridge $((X + 25)) $((Y + 5)) $((X + 25)) $((Y + 7))
peeps_motorway $((X + 25)) $((Y + 8)) $((X + 25)) $((Y + 12))
peeps_motorway $((X + 24)) $((Y + 12)) $((X + 24)) $((Y + 8))
peeps_motorway bridge $((X + 24)) $((Y + 7)) $((X + 24)) $((Y + 5))
peeps_motorway $((X + 24)) $((Y + 4)) $((X + 24)) $((Y + 1))
peeps_motorway $((X + 24)) $((Y + 1)) $((X + 21)) $((Y + 1))
peeps_motorway $((X + 21)) $((Y + 1)) $((X + 21)) $((Y + 4))
peeps_motorway $((X + 21)) $((Y + 4)) $((X + 15)) $((Y + 4))
peeps_motorway $((X + 15)) $((Y + 4)) $((X + 15)) $((Y + 1))
peeps_motorway $((X + 15)) $((Y + 1)) $X $((Y + 1))
peeps_motorway $((X + 18)) $((Y + 4)) $((X + 18)) $((Y + 7))
peeps_motorway $((X + 18)) $((Y + 7)) $((X + 12)) $((Y + 7))
peeps_motorway $((X + 12)) $((Y + 7)) $((X + 12)) $((Y + 1))
peeps_motorway try waypoint $((X + 18)) $Y
peeps_motorway try waypoint $((X + 24)) $((Y + 3))
peeps_motorway $X $la $((X + 30)) $la
peeps_motorway $((X + 30)) $la $((X + 30)) $((la + 2))
peeps_motorway $((X + 30)) $((la + 2)) $X $((la + 2))
peeps_motorway $X $((la + 2)) $X $la
peeps_motorway $((X + 20)) $la $((X + 20)) $((la + 2))
peeps_motorway $((X + 30)) $wa $X $wa
peeps_motorway $X $wa $X $((wa + 2))
peeps_motorway $X $((wa + 2)) $((X + 30)) $((wa + 2))
peeps_motorway $((X + 30)) $((wa + 2)) $((X + 30)) $wa
peeps_motorway try waypoint $((X + 24)) $((wa + 2))"
# The test patch, 18 rows down, one group a line: a pair with a bend and the old refusals (a script's drag across the
# pair, since a player's drag there builds a bridge), a lone side with a split and two merges, bridges per side with what keeps
# clear of their heads, the slope rules on the hill, bends onto roads, and a waypoint built, kept by a drag over it,
# refused by a removal drag and removed. Beside the patch, a pair climbs and leaves a hill along Y. A road bridge
# over it keeps a gantry out, and one over a gantry is refused. A waypoint and a side's stretch are removed and
# relaid on the hilltop. Below and beside the hill: a side fed into a bend the wrong way, a bridge and a tunnel
# between sides running opposite ways, a tunnel onto road, a stop before a tunnel, a road between two sides, a merge
# whose joining side is bulldozed, a split across a median, and a depot and a road bridge at a sloped end. Then a
# split across the median, a tunnel per axis with a ramp, a bend, a road end and a tunnel too close to a mouth, a
# town road and a bend at a motorway end, and a fast-lane merge laid and removed. A slope strip climbs to a bridge
# head and down to a ramp on each axis. A side along X and a pair along Y cross a hill, then flat ground on a bridge.
# Arrows go on every 4th tile, so both bridges' ramped heads and a slope of each hill lie on such tiles. The X side
# runs the other way to the slope strip's and crosses a second hill. Then check_caches and peeps_check look for stale
# walk zones.
tx=$X
ty=$((Y + 18))
checks="peeps_motorway $tx $ty $((tx + 10)) $ty
peeps_motorway $((tx + 10)) $ty $((tx + 10)) $((ty + 4))
peeps_motorway $((tx + 9)) $((ty + 1)) $tx $((ty + 1))
peeps_motorway $((tx + 3)) $((ty + 1)) $((tx + 5)) $((ty + 1))
peeps_motorway $((tx + 9)) $((ty + 1)) $((tx + 9)) $((ty - 2))
peeps_motorway try road $((tx + 2)) $((ty - 1)) $((tx + 2)) $ty
peeps_motorway info $((tx + 2)) $ty
peeps_motorway try waypoint $((tx + 2)) $ty
peeps_motorway try road $((tx + 3)) $((ty - 1)) $((tx + 3)) $ty
peeps_motorway try road $((tx + 4)) $((ty - 1)) $((tx + 4)) $ty
peeps_motorway try road $((tx + 5)) $((ty - 1)) $((tx + 5)) $ty
peeps_motorway try road $((tx + 6)) $((ty - 1)) $((tx + 6)) $ty
peeps_motorway try road $((tx + 9)) $((ty - 1)) $((tx + 9)) $ty
peeps_motorway try road $((tx + 4)) $((ty + 2)) $((tx + 4)) $((ty + 1))
peeps_motorway try road $((tx + 11)) $((ty + 2)) $((tx + 10)) $((ty + 2))
peeps_motorway try road $((tx + 7)) $ty $((tx + 7)) $((ty + 1))
peeps_motorway try scriptroad $((tx + 3)) $((ty - 2)) $((tx + 3)) $((ty + 3))
peeps_motorway try mwayroad $tx $((ty - 3)) $((tx + 4)) $((ty - 3))
peeps_motorway try oneway $((tx + 1)) $ty $((tx + 2)) $ty
peeps_motorway try tram $((tx + 1)) $ty $((tx + 2)) $ty
peeps_motorway try stop $((tx + 1)) $ty
peeps_motorway try depot $((tx + 1)) $((ty - 3))
peeps_motorway try waypoint $((tx + 10)) $ty
peeps_motorway try lights $((tx + 1)) $ty
peeps_motorway try rail $((tx + 1)) $ty
peeps_motorway try convert $tx $ty $((tx + 4)) $ty
peeps_motorway try road $tx $((ty - 3)) $((tx + 4)) $((ty - 3))
peeps_motorway try convertto $tx $((ty - 3)) $((tx + 4)) $((ty - 3))
peeps_motorway try roadremove $((tx + 1)) $ty $((tx + 2)) $ty
peeps_motorway try roadremove $((tx + 2)) $((ty - 1)) $((tx + 2)) $ty
peeps_motorway info $((tx + 2)) $ty
peeps_motorway $tx $((ty + 8)) $((tx + 10)) $((ty + 8))
peeps_motorway $((tx + 5)) $((ty + 8)) $((tx + 5)) $((ty + 5))
peeps_motorway info $((tx + 5)) $((ty + 8))
peeps_motorway $((tx + 1)) $((ty + 5)) $((tx + 1)) $((ty + 8))
peeps_motorway info $((tx + 1)) $((ty + 8))
peeps_motorway $((tx + 9)) $((ty + 5)) $((tx + 9)) $((ty + 8))
peeps_motorway info $((tx + 9)) $((ty + 8))
peeps_motorway $((tx + 7)) $((ty + 11)) $((tx + 7)) $((ty + 8))
peeps_motorway $((tx + 7)) $((ty + 5)) $((tx + 7)) $((ty + 8))
peeps_motorway $((tx + 10)) $((ty + 2)) $((tx + 10)) $((ty + 2))
peeps_motorway $((tx + 5)) $((ty + 5)) $((tx + 5)) $((ty + 7)) remove
peeps_motorway info $((tx + 5)) $((ty + 8))
peeps_motorway $((tx + 12)) $((ty + 4)) $((tx + 14)) $((ty + 4))
peeps_motorway bridge $((tx + 15)) $((ty + 4)) $((tx + 18)) $((ty + 4))
peeps_motorway info $((tx + 15)) $((ty + 4))
peeps_motorway try waypoint $((tx + 15)) $((ty + 4))
peeps_motorway $((tx + 19)) $((ty + 4)) $((tx + 23)) $((ty + 4))
peeps_motorway $((tx + 20)) $((ty + 1)) $((tx + 20)) $((ty + 4))
peeps_motorway try road $((tx + 20)) $((ty + 3)) $((tx + 20)) $((ty + 4))
peeps_motorway try road $((tx + 21)) $((ty + 3)) $((tx + 21)) $((ty + 4))
peeps_motorway $((tx + 23)) $((ty + 5)) $((tx + 19)) $((ty + 5))
peeps_motorway bridge $((tx + 18)) $((ty + 5)) $((tx + 15)) $((ty + 5))
peeps_motorway info $((tx + 18)) $((ty + 5))
peeps_motorway $((tx + 14)) $((ty + 5)) $((tx + 13)) $((ty + 5))
peeps_motorway $((tx + 13)) $((ty + 5)) $((tx + 13)) $((ty + 8))
peeps_motorway $((tx + 12)) $((ty + 5)) $((tx + 12)) $((ty + 5))
peeps_motorway try road $((tx + 11)) $((ty + 5)) $((tx + 12)) $((ty + 5))
peeps_motorway $((tx + 16)) $((ty + 9)) $((tx + 17)) $((ty + 9))
peeps_motorway try road $((tx + 18)) $((ty + 9)) $((tx + 19)) $((ty + 9))
peeps_motorway bridge $((tx + 15)) $((ty + 9)) $((tx + 12)) $((ty + 9))
peeps_motorway bridge $((tx + 15)) $((ty + 10)) $((tx + 12)) $((ty + 10))
peeps_motorway try road $((tx + 16)) $((ty + 10)) $((tx + 17)) $((ty + 10))
peeps_motorway try stub $((tx + 18)) $((ty + 10)) $((tx + 19)) $((ty + 10))
peeps_motorway $((tx + 17)) $((ty + 10)) $((tx + 16)) $((ty + 10))
peeps_motorway $((tx + 12)) $((ty + 4)) $((tx + 23)) $((ty + 4)) remove
peeps_motorway info $((tx + 16)) $((ty + 4))
peeps_motorway info $((tx + 16)) $((ty + 5))
peeps_motorway $((tx + 10)) $((ty + 12)) $((tx + 22)) $((ty + 12))
peeps_motorway try road $((tx + 13)) $((ty + 11)) $((tx + 13)) $((ty + 12))
peeps_motorway $((tx + 16)) $((ty + 13)) $((tx + 14)) $((ty + 13))
peeps_motorway $((tx + 16)) $((ty + 13)) $((tx + 12)) $((ty + 13))
peeps_motorway $((tx + 13)) $((ty + 14)) $((tx + 17)) $((ty + 14))
peeps_motorway try road $((tx + 11)) $((ty + 14)) $((tx + 12)) $((ty + 14))
peeps_motorway try stub $((tx + 21)) $((ty + 14)) $((tx + 22)) $((ty + 14))
peeps_motorway $((tx + 18)) $((ty + 14)) $((tx + 20)) $((ty + 14))
peeps_motorway $tx $((ty + 17)) $((tx + 4)) $((ty + 17))
peeps_motorway $((tx + 4)) $((ty + 17)) $((tx + 4)) $((ty + 19))
peeps_motorway $((tx + 4)) $((ty + 18)) $((tx + 4)) $((ty + 19)) remove
peeps_motorway try road $((tx + 4)) $((ty + 19)) $((tx + 4)) $((ty + 18))
peeps_motorway $((tx + 8)) $((ty + 17)) $((tx + 8)) $((ty + 17))
peeps_motorway try road $((tx + 9)) $((ty + 17)) $((tx + 11)) $((ty + 17))
peeps_motorway $((tx + 8)) $((ty + 19)) $((tx + 8)) $((ty + 17))
peeps_motorway info $((tx + 1)) $((ty + 17))
peeps_motorway try waypoint $((tx + 1)) $((ty + 17))
peeps_motorway info $((tx + 1)) $((ty + 17))
peeps_motorway $tx $((ty + 17)) $((tx + 3)) $((ty + 17))
peeps_motorway $tx $((ty + 17)) $((tx + 2)) $((ty + 17)) remove
peeps_motorway try waypointremove $((tx + 1)) $((ty + 17))
peeps_motorway info $((tx + 1)) $((ty + 17))
peeps_motorway $((X + 28)) $((Y + 19)) $((X + 28)) $((Y + 29))
peeps_motorway $((X + 27)) $((Y + 29)) $((X + 27)) $((Y + 19))
peeps_motorway try roadbridge $((X + 26)) $((Y + 28)) $((X + 29)) $((Y + 28))
peeps_motorway try waypoint $((X + 27)) $((Y + 28))
peeps_motorway try waypoint $((X + 28)) $((Y + 20))
peeps_motorway try roadbridge $((X + 26)) $((Y + 20)) $((X + 29)) $((Y + 20))
peeps_motorway try waypoint $((X + 27)) $((Y + 23))
peeps_motorway try waypointremove $((X + 27)) $((Y + 23))
peeps_motorway $((X + 27)) $((Y + 24)) $((X + 27)) $((Y + 22)) remove
peeps_motorway $((X + 27)) $((Y + 24)) $((X + 27)) $((Y + 22))
peeps_motorway $((X + 24)) $((Y + 31)) $((X + 28)) $((Y + 31))
peeps_motorway $((X + 28)) $((Y + 31)) $((X + 28)) $((Y + 34))
peeps_motorway $((X + 28)) $((Y + 32)) $((X + 28)) $((Y + 34)) remove
peeps_motorway $((X + 28)) $((Y + 33)) $((X + 28)) $((Y + 32))
peeps_motorway $((X + 28)) $((Y + 32)) $((X + 28)) $((Y + 34))
peeps_motorway $((X + 13)) $((Y + 38)) $((X + 15)) $((Y + 38))
peeps_motorway $((X + 23)) $((Y + 38)) $((X + 19)) $((Y + 38))
peeps_motorway bridge $((X + 16)) $((Y + 38)) $((X + 18)) $((Y + 38))
peeps_motorway try stub $((X + 30)) $((Y + 23)) $((X + 31)) $((Y + 23))
peeps_motorway tunnel $((X + 29)) $((Y + 23))
peeps_motorway $((X + 31)) $((Y + 24)) $((X + 30)) $((Y + 24))
peeps_motorway $((X + 22)) $((Y + 24)) $((X + 24)) $((Y + 24))
peeps_motorway tunnel $((X + 29)) $((Y + 24))
peeps_motorway tunnel $((X + 29)) $((Y + 25))
peeps_motorway try road $((X + 31)) $((Y + 25)) $((X + 30)) $((Y + 25))
peeps_motorway try stop $((X + 30)) $((Y + 25)) $((X + 31)) $((Y + 25))
peeps_motorway $((X + 30)) $((Y + 30)) $((X + 30)) $((Y + 34))
peeps_motorway $((X + 31)) $((Y + 30)) $((X + 31)) $((Y + 34))
peeps_motorway try road $((X + 30)) $((Y + 32)) $((X + 31)) $((Y + 32))
peeps_motorway $((X + 13)) $((Y + 36)) $((X + 21)) $((Y + 36))
peeps_motorway $((X + 17)) $((Y + 34)) $((X + 17)) $((Y + 36))
peeps_motorway info $((X + 17)) $((Y + 36))
peeps_motorway try clear $((X + 17)) $((Y + 35))
peeps_motorway info $((X + 17)) $((Y + 36))
peeps_motorway $((X + 26)) $((Y + 38)) $((X + 30)) $((Y + 38))
peeps_motorway $((X + 30)) $((Y + 37)) $((X + 26)) $((Y + 37))
peeps_motorway $((X + 28)) $((Y + 38)) $((X + 28)) $((Y + 37))
peeps_motorway try roaddepot $((tx + 12)) $((ty + 14)) $((tx + 13)) $((ty + 14))
peeps_motorway try roadbridge $((tx + 9)) $((ty + 14)) $((tx + 12)) $((ty + 14))
peeps_motorway $((tx + 8)) $ty $((tx + 8)) $((ty + 1))
peeps_motorway tunnel $((X + 4)) $((Y + 58))
peeps_motorway $((X + 2)) $((Y + 58)) $((X + 12)) $((Y + 58))
peeps_motorway try road $((X + 8)) $((Y + 57)) $((X + 8)) $((Y + 58))
peeps_motorway try road $((X + 9)) $((Y + 57)) $((X + 9)) $((Y + 58))
peeps_motorway $((X + 2)) $((Y + 56)) $((X + 2)) $((Y + 58))
peeps_motorway try road $((X + 1)) $((Y + 58)) $((X + 2)) $((Y + 58))
peeps_motorway $((X + 7)) $((Y + 59)) $((X + 12)) $((Y + 59))
peeps_motorway try road $((X + 8)) $((Y + 60)) $((X + 8)) $((Y + 59))
peeps_motorway tunnel $((X + 6)) $((Y + 59))
peeps_motorway tunnel $((X + 20)) $((Y + 61))
peeps_motorway $((X + 20)) $((Y + 58)) $((X + 20)) $((Y + 68))
peeps_motorway try road $((X + 21)) $((Y + 65)) $((X + 20)) $((Y + 65))
peeps_motorway try townroad $((X + 20)) $((Y + 69)) $((X + 20)) $((Y + 68))
peeps_motorway try road $((X + 20)) $((Y + 69)) $((X + 20)) $((Y + 68))
peeps_motorway $((X + 20)) $((Y + 68)) $((X + 22)) $((Y + 68))
peeps_motorway $((X + 22)) $((Y + 58)) $((X + 30)) $((Y + 58))
peeps_motorway $((X + 26)) $((Y + 61)) $((X + 26)) $((Y + 58))
peeps_motorway info $((X + 26)) $((Y + 58))
peeps_motorway $((X + 26)) $((Y + 61)) $((X + 26)) $((Y + 59)) remove
peeps_motorway info $((X + 26)) $((Y + 58))
peeps_motorway $((X - 2)) $((Y + 64)) $X $((Y + 64))
peeps_motorway bridge $((X + 1)) $((Y + 64)) $((X + 6)) $((Y + 64))
peeps_motorway $((X + 7)) $((Y + 64)) $((X + 12)) $((Y + 64))
peeps_motorway try road $((X + 9)) $((Y + 66)) $((X + 9)) $((Y + 64))
peeps_motorway $((X + 13)) $((Y + 70)) $((X + 9)) $((Y + 70))
peeps_motorway bridge $((X + 8)) $((Y + 70)) $((X + 4)) $((Y + 70))
peeps_motorway $((X + 3)) $((Y + 70)) $((X - 2)) $((Y + 70))
peeps_motorway $((X + 30)) $((Y + 60)) $((X + 30)) $((Y + 63))
peeps_motorway bridge $((X + 30)) $((Y + 64)) $((X + 30)) $((Y + 68))
peeps_motorway $((X + 30)) $((Y + 69)) $((X + 30)) $((Y + 71))
peeps_motorway $((X + 29)) $((Y + 71)) $((X + 29)) $((Y + 69))
peeps_motorway bridge $((X + 29)) $((Y + 68)) $((X + 29)) $((Y + 64))
peeps_motorway $((X + 29)) $((Y + 63)) $((X + 29)) $((Y + 60))
peeps_motorway $((X + 16)) $((Y + 58)) $((X + 16)) $((Y + 60))
peeps_motorway bridge $((X + 16)) $((Y + 61)) $((X + 16)) $((Y + 66))
peeps_motorway $((X + 16)) $((Y + 67)) $((X + 16)) $((Y + 70))
peeps_motorway try road $((X + 14)) $((Y + 69)) $((X + 16)) $((Y + 69))
peeps_motorway info $X $((Y + 64))
peeps_motorway info $((X + 8)) $((Y + 64))
peeps_motorway info $((X + 16)) $((Y + 60))
peeps_motorway info $((X + 16)) $((Y + 68))
check_caches
peeps_check"
for tile in "$((X + 28)) $((Y + 21))" "$((X + 27)) $((Y + 21))" "$((X + 28)) $((Y + 26))" "$((X + 27)) $((Y + 26))" "$((tx + 10)) $ty" "$((tx + 13)) $((ty + 12))" "$((tx + 13)) $((ty + 13))" "$((tx + 12)) $((ty + 12))" "$((tx + 4)) $((ty + 17))"; do
	checks+=$'\n'"peeps_motorway info $tile"
done
# Once the AI joins its roads: each ramp, the merge and split, every bend, the tunnel and bridge heads, the tiles either
# side of where the sides part and the loops' junctions, then a ramp at a bridge head and a road and a motorway side onto
# the far edge of a ramp, which must be refused.
ramps=""
for tile in "$((X + 9)) $Y" "$((X + 8)) $((Y + 1))" "$((X + 25)) $((Y + 10))" "$((X + 24)) $((Y + 10))" "$((X + 15)) $((Y + 7))" "$((X + 12)) $((Y + 1))" "$((X + 18)) $((Y + 4))" \
		"$((X + 18)) $((Y + 7))" "$((X + 12)) $((Y + 7))" \
		"$((X + 25)) $Y" "$((X + 24)) $((Y + 1))" "$((X + 21)) $((Y + 1))" "$((X + 21)) $((Y + 4))" "$((X + 15)) $((Y + 4))" "$((X + 15)) $((Y + 1))" \
		"$((X + 3)) $Y" "$((X + 5)) $Y" "$((X + 5)) $((Y + 1))" "$((X + 3)) $((Y + 1))" "$((X + 25)) $((Y + 5))" "$((X + 24)) $((Y + 7))" \
		"$((X + 14)) $Y" "$((X + 15)) $Y" "$((X + 16)) $Y" "$((X + 20)) $Y" "$((X + 21)) $Y" "$X $Y" "$((X + 18)) $Y" "$((X + 24)) $((Y + 3))" \
		"$((X + 8)) $la" "$((X + 12)) $la" "$((X + 8)) $((la + 2))" "$((X + 12)) $((la + 2))" "$((X + 20)) $la" "$((X + 20)) $((la + 1))" "$((X + 20)) $((la + 2))" \
		"$((X + 16)) $la" "$((X + 4)) $((la + 2))" "$((X + 8)) $wa" "$((X + 12)) $((wa + 2))"; do
	ramps+="peeps_motorway info $tile"$'\n'
done
ramps+="peeps_motorway try road $((X + 26)) $((Y + 4)) $((X + 25)) $((Y + 4))"
ramps+=$'\n'"peeps_motorway try road $((X + 16)) $((la + 1)) $((X + 16)) $la"
ramps+=$'\n'"peeps_motorway $((X + 16)) $((la + 1)) $((X + 16)) $la"
ramps+=$'\n'"check_caches"$'\n'"peeps_check"
# Each month logs its console lines to m<N>.txt.
month_lines=("" "$scene"$'\n'"$checks" "$ramps" "" "")
for i in 1 2 3 4; do
	{
		echo "script m$i.txt"
		echo "getdate"
		[ -z "${month_lines[$i]}" ] || printf '%s\n' "${month_lines[$i]}"
		echo "script"
		if [ "$i" -lt 4 ]; then echo "schedule on-next-calendar-month scripts/m$((i + 1)).scr"; else printf 'save motorway\nquit\n'; fi
	} > "$W/scripts/m$i.scr"
done

(cd "$W" && exec timeout 900 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-5}" -d script=5 > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=
grep -h "MWAY" "$W/run.log" | sed 's/.*MWAY /motorway: /'
cat "$W"/m*.txt 2>/dev/null | grep -h "^motorway,\|cache\|^Peep homes\|desync\|mismatch" || true
[ "$X" -ge 0 ] || exit 0
[ -f "$W/save/motorway.sav" ] || { echo "motorway: no end save"; exit 1; }
# Fail on a wrong-way or stuck bus, a failed check, or any console line that differs from expected.txt. At the default
# origin and seed, BLESS=1 writes this run's lines as the new expected ones after a hand check.
failed=0
last_moves=$(grep -h "MWAY moves" "$W/run.log" | tail -1)
[[ "$last_moves" == *"wrong 0 stuck 0"* ]] || { echo "motorway: FAIL wrong-way or stuck buses"; failed=1; }
checks_ok=$(cat "$W"/m*.txt | grep -c "^Peep homes ok" || true)
[ "$checks_ok" -eq 2 ] || { echo "motorway: FAIL $checks_ok of 2 peeps_check lines ok"; failed=1; }
! cat "$W"/m*.txt | grep -qi "cache\|desync\|mismatch" || { echo "motorway: FAIL check_caches"; failed=1; }
if [ "$X" -eq 48 ] && [ "$Y" -eq 136 ] && [ "${SEED:-5}" -eq 5 ]; then
	cat "$W"/m*.txt | grep -h "^motorway," > "$W/motorway_lines.txt" || true
	if [ "${BLESS:-0}" = 1 ]; then
		cp "$W/motorway_lines.txt" "$here/expected.txt"
	elif ! diff "$here/expected.txt" "$W/motorway_lines.txt" > "$W/expected.diff"; then
		echo "motorway: FAIL console lines differ from expected.txt, see $W/expected.diff"
		failed=1
	fi
fi
[ "$failed" -eq 0 ] && echo "motorway: all checks ok"
exit "$failed"
