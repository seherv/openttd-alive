#!/usr/bin/env bash
# Usage: run.sh <work dir> <binary>. Plays the flat 256x256 scene map (testlib.sh scene_map) headless for 4 months, then
# loads its save for a fifth. The console lays the diagonal road runs: one up the screen (Road N-S), one across it (Road
# E-W), a parallel pair of E-W runs, spur G and run T. DiagonalShow joins straight roads to their ends and runs buses through each, both
# ways, articulated vehicles over the pair and a tram beside spur G. Line T times run T against line S's staircase. The
# console takes up spur G's end piece next to a posed bus, so it turns back at the open end, and lays it again next to
# another. Run V turns a right angle into another run. In February the AI bulldozes the upper carriageway's piece on one tile
# of the pair, so buses north turn across the median at its open end, until the console lays it again after March. A bus held on the pair
# queues the rest, the console breaks down a vehicle on a piece, and the AI reverses buses on a run and on the pair. The bus sampler checks every vehicle on a piece stays in its piece's half tile, and on a straight's bent half on the drawn road. Buses cross every spread end both ways.
# A test patch below them tries every refusal, each slope class, terraforming under a piece, plain removal of one half,
# drags off the run and off the map edge. A bus the AI stops on a piece tests building and removing under a vehicle.
# A run laid into a town's streets tests town growth beside it. The loaded save repeats the info lines, so a round trip
# that loses a piece shows. SCENE_X=-1 only prints the towns.
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")
# The scene stays clear of the scene map's town pocket, and the town's spot comes from a SCENE_X=-1 run.
X=${SCENE_X:-40}
Y=${SCENE_Y:-60}
# The town runs aim 8 tiles into the pocket from Corvera's centre (242, 216), so all four stay on its flat ground.
TOWN=${TOWN:-0}
TOWN_X=${TOWN_X:-234}
TOWN_Y=${TOWN_Y:-224}

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf"
for grf in "$ROOT/industryset/build/peeps_industries.grf" "$ROOT/vehicleset/build/peeps_road_vehicles.grf" "$ROOT/roadset/build/peeps_roads.grf"; do
	cp "$grf" "$W/newgrf/"
done
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/DiagonalShow" "$W/ai/"
scene_map "$W/scene_map.png"
printf 'SCENE_X <- %d;\nSCENE_Y <- %d;\n' "$X" "$Y" > "$W/ai/DiagonalShow/scene.nut"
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
competitor_speed = 4
infinite_money = true
[economy]
day_length_factor = 1
max_town_heightlevel = 2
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
{
	echo "start_ai DiagonalShow"
	echo "peeps_drivers waive"
	if [ "$X" -ge 0 ]; then echo "schedule on-next-calendar-month scripts/m1.scr"; else echo "schedule on-next-calendar-month scripts/quit.scr"; fi
} > "$W/scripts/game_start.scr"
echo "quit" > "$W/scripts/quit.scr"

d() { echo "peeps_diagroad $*"; }
t() { echo "peeps_motorway try $*"; }
info() { echo "peeps_diagroad info $1 $2"; }
ends() { echo "peeps_diagroad ends $1 $2"; }
R=$((Y + 48))

# The bus runs: run A across the screen, run B up it, and the pair, two E-W runs that share their middle tiles.
scene() {
	d build $((X + 10)) $((Y + 2)) $((X + 6)) $((Y + 5)) upper
	d build $((X + 20)) $((Y + 2)) $((X + 24)) $((Y + 6)) left
	d build $((X + 18)) $((Y + 10)) $((X + 15)) $((Y + 12)) upper
	d build $((X + 24)) $((Y + 16)) $((X + 20)) $((Y + 19)) upper
	d build $((X + 3)) $((Y + 16)) $X $((Y + 18)) upper
	d build $X $((Y + 19)) $((X + 3)) $((Y + 21)) left
	d build $((X + 10)) $((Y + 16)) $((X + 6)) $((Y + 19)) upper
	d build $((X + 10)) $((Y + 16)) $((X + 7)) $((Y + 20)) lower
	d build $((X + 2)) $((R + 5)) $((X + 2)) $((R + 5)) upper
	d build $((X + 12)) $((R + 3)) $((X + 12)) $((R + 3)) upper
	d build $((X + 12)) $((R + 3)) $((X + 12)) $((R + 3)) lower
	for tile in "$((X + 10)) $((Y + 2))" "$((X + 9)) $((Y + 2))" "$((X + 6)) $((Y + 5))" "$((X + 20)) $((Y + 2))" "$((X + 21)) $((Y + 2))" \
			"$((X + 24)) $((Y + 6))" "$((X + 10)) $((Y + 16))" "$((X + 9)) $((Y + 17))" "$((X + 9)) $((Y + 16))" "$((X + 10)) $((Y + 17))" \
			"$((X + 18)) $((Y + 10))" "$((X + 15)) $((Y + 12))" "$((X + 24)) $((Y + 16))" "$((X + 20)) $((Y + 19))" \
			"$((X + 3)) $((Y + 16))" "$X $((Y + 18))" "$X $((Y + 19))" "$((X + 3)) $((Y + 21))"; do
		info $tile
	done
	info $((X + 2)) $((R + 5))
	info $((X + 12)) $((R + 3))
}

# The end kinds of the lone piece and its neighbours, the lone pair, run A's end into a straight, its straight, and run
# V's corner. Then each other run's end pieces and the straights past them.
ends_lines() {
	for tile in "$((X + 2)) $((R + 5))" "$((X + 1)) $((R + 5))" "$((X + 2)) $((R + 4))" "$((X + 1)) $((R + 6))" "$((X + 12)) $((R + 3))" \
			"$((X + 10)) $((Y + 2))" "$((X + 10)) $((Y + 1))" "$((X + 6)) $((Y + 5))" "$((X + 6)) $((Y + 6))" "$X $((Y + 18))" "$X $((Y + 19))" \
			"$((X + 20)) $((Y + 2))" "$((X + 20)) $((Y + 1))" "$((X + 24)) $((Y + 6))" "$((X + 25)) $((Y + 6))" \
			"$((X + 10)) $((Y + 16))" "$((X + 10)) $((Y + 15))" "$((X + 11)) $((Y + 16))" "$((X + 6)) $((Y + 19))" "$((X + 6)) $((Y + 20))" \
			"$((X + 7)) $((Y + 20))" "$((X + 18)) $((Y + 10))" "$((X + 18)) $((Y + 9))" "$((X + 15)) $((Y + 12))" "$((X + 24)) $((Y + 16))" \
			"$((X + 24)) $((Y + 15))" "$((X + 20)) $((Y + 19))" "$((X + 20)) $((Y + 20))" "$((X + 3)) $((Y + 16))" "$((X + 3)) $((Y + 15))" \
			"$((X + 3)) $((Y + 21))" "$((X + 3)) $((Y + 22))"; do
		ends $tile
	done
}

# The test patch, one row of cases a group. Row 1: what refuses a piece, and what a piece refuses.
patch() {
	local r=$((Y + 32))
	# A corner whose road bits are a piece's, a crossroads and a tram tile.
	t scriptroad $((X + 1)) $((r + 1)) $((X + 3)) $((r + 1))
	t scriptroad $((X + 3)) $((r + 1)) $((X + 3)) $((r + 3))
	d build $((X + 3)) $((r + 1)) $((X + 3)) $((r + 1)) right
	t road $((X + 5)) $((r + 1)) $((X + 7)) $((r + 1))
	t road $((X + 6)) $r $((X + 6)) $((r + 2))
	d build $((X + 6)) $((r + 1)) $((X + 6)) $((r + 1)) upper
	t tram $((X + 9)) $r $((X + 9)) $((r + 2))
	d build $((X + 9)) $((r + 1)) $((X + 9)) $((r + 1)) left
	d build $((X + 9)) $((r + 4)) $((X + 9)) $((r + 4)) left tram
	# Motorway and Street.
	d build $((X + 11)) $((r + 1)) $((X + 11)) $((r + 1)) upper motorway
	d build $((X + 13)) $((r + 1)) $((X + 13)) $((r + 1)) upper street
	info $((X + 13)) $((r + 1))
	# A crossing piece, then the parallel pair, then a piece already there.
	d build $((X + 15)) $((r + 1)) $((X + 15)) $((r + 1)) upper
	d build $((X + 15)) $((r + 1)) $((X + 15)) $((r + 1)) left
	d build $((X + 15)) $((r + 1)) $((X + 15)) $((r + 1)) lower
	d build $((X + 15)) $((r + 1)) $((X + 15)) $((r + 1)) upper
	info $((X + 15)) $((r + 1))
	# A straight road dragged onto the pair passes it. Tram onto a piece is refused at that tile.
	t road $((X + 15)) $((r - 1)) $((X + 15)) $((r + 1))
	info $((X + 15)) $((r + 1))
	d build $((X + 11)) $((r + 3)) $((X + 11)) $((r + 3)) left
	t tram $((X + 11)) $((r + 2)) $((X + 11)) $((r + 4))
	info $((X + 11)) $((r + 3))
	# What a single piece refuses: a stop, a level crossing, lights, one-way, motorway conversion, a town's road.
	d build $((X + 17)) $((r + 1)) $((X + 17)) $((r + 1)) upper
	t stop $((X + 17)) $((r + 1))
	t rail $((X + 17)) $((r + 1))
	t lights $((X + 15)) $((r + 1))
	t oneway $((X + 17)) $r $((X + 17)) $((r + 1))
	t convertto $((X + 17)) $((r + 1)) $((X + 17)) $((r + 1))
	t townroad $((X + 17)) $((r + 1)) $((X + 17)) $((r + 2))
	t townroad $((X + 15)) $((r + 1)) $((X + 15)) $((r + 2))
	t road $((X + 17)) $((r + 3)) $((X + 17)) $((r + 1))
	info $((X + 17)) $((r + 1))
	info $((X + 17)) $((r + 2))
	# Street converted to Road keeps its piece.
	t convert $((X + 13)) $((r + 1)) $((X + 13)) $((r + 1))
	info $((X + 13)) $((r + 1))
	# Plain removal of one half of the pair takes its whole piece and leaves the other. The bulldozer takes the rest.
	d build $((X + 19)) $((r + 1)) $((X + 19)) $((r + 1)) left
	d build $((X + 19)) $((r + 1)) $((X + 19)) $((r + 1)) right
	t roadremove $((X + 19)) $r $((X + 19)) $((r + 1))
	info $((X + 19)) $((r + 1))
	t clear $((X + 19)) $((r + 1))
	info $((X + 19)) $((r + 1))
	t clear $((X + 13)) $((r + 1))
	info $((X + 13)) $((r + 1))

	# Row 2, the slope classes, each on its own tile: one corner up under the level half, under the raised half and
	# beside it; an inclined tile; a steep tile; three corners up under the level half and under the other; terraforming
	# under a laid piece.
	r=$((Y + 38))
	d raise $((X + 1)) $r n
	d build $((X + 1)) $r $((X + 1)) $r lower
	d raise $((X + 4)) $r n
	d build $((X + 4)) $r $((X + 4)) $r upper
	d raise $((X + 7)) $r n
	d build $((X + 7)) $r $((X + 7)) $r left
	d raise $((X + 10)) $r n
	d raise $((X + 10)) $r e
	d build $((X + 10)) $r $((X + 10)) $r upper
	d raise $((X + 13)) $r n
	d raise $((X + 13)) $r n
	d build $((X + 13)) $r $((X + 13)) $r lower
	d raise $((X + 16)) $r n
	d raise $((X + 16)) $r e
	d raise $((X + 16)) $r w
	d build $((X + 16)) $r $((X + 16)) $r upper
	d raise $((X + 19)) $r n
	d raise $((X + 19)) $r e
	d raise $((X + 19)) $r w
	d build $((X + 19)) $r $((X + 19)) $r lower
	d build $((X + 22)) $r $((X + 22)) $r upper
	d raise $((X + 22)) $r s
	d raise $((X + 22)) $r n
	d lower $((X + 22)) $r s
	d build $((X + 25)) $r $((X + 25)) $r lower
	d build $((X + 25)) $r $((X + 25)) $r upper
	d raise $((X + 25)) $r n
	for x in 1 4 7 10 13 16 19 22 25; do info $((X + x)) $r; done

	# Row 3, drags: off the run, a run stopped by a road in its way, a run off the map edge, a run laid and taken up, and
	# a removal with nothing there.
	r=$((Y + 42))
	d build $((X + 1)) $r $((X + 3)) $r upper
	t road $((X + 8)) $((r + 1)) $((X + 8)) $((r + 1))
	d build $((X + 10)) $r $((X + 6)) $((r + 3)) upper
	for tile in "$((X + 10)) $r" "$((X + 9)) $r" "$((X + 9)) $((r + 1))" "$((X + 8)) $((r + 1))" "$((X + 7)) $((r + 2))"; do info $tile; done
	# The map's x edge is sea on SEED 5, so the run toward it stops at the water. A piece on the edge row itself is off the
	# map.
	d build 3 $r 1 $((r + 2)) upper
	d build 3 $r 0 $((r + 2)) upper
	info 3 $r
	d build 0 $r 0 $r lower
	d remove 3 $r 0 $((r + 2)) upper
	d build $((X + 20)) $r $((X + 16)) $((r + 3)) upper
	d remove $((X + 20)) $r $((X + 16)) $((r + 3)) upper
	info $((X + 18)) $((r + 1))
	d remove $((X + 20)) $r $((X + 16)) $((r + 3)) upper
}

# Four runs from 8 tiles out toward the town spot, the first from it toward Corvera's centre, each stopped by the first
# house or street, then the town grown round them. The count before and after shows growth kept every piece.
town() {
	d build $((TOWN_X + 1)) $((TOWN_Y - 1)) $((TOWN_X + 8)) $((TOWN_Y - 8)) upper
	d build $((TOWN_X - 8)) $((TOWN_Y + 8)) $((TOWN_X - 1)) $((TOWN_Y + 1)) upper
	d build $((TOWN_X - 8)) $((TOWN_Y - 8)) $((TOWN_X - 1)) $((TOWN_Y - 1)) left
	d build $((TOWN_X + 8)) $((TOWN_Y + 8)) $((TOWN_X + 1)) $((TOWN_Y + 1)) left
	d count
	echo "peeps_grow 300 $TOWN"
	d count
}

{
	scene
	ends_lines
	patch
	town
	echo "check_caches"
	echo "peeps_check"
	echo "peeps_roadruns buses 20000 1"
} > "$W/scripts/m1_lines.txt"
# Month 2: the AI stopped bus A 0 on run A's (x+8, y+3). Every change there must wait for it. A G bus stands on spur G's
# (x+16, y+12), and its end piece beyond goes. A vehicle on a piece breaks down.
{
	info $((X + 8)) $((Y + 3))
	d remove $((X + 8)) $((Y + 3)) $((X + 8)) $((Y + 3)) lower
	d build $((X + 8)) $((Y + 3)) $((X + 8)) $((Y + 3)) upper
	t clear $((X + 8)) $((Y + 3))
	d raise $((X + 8)) $((Y + 3)) s
	info $((X + 8)) $((Y + 3))
	d remove $((X + 15)) $((Y + 12)) $((X + 15)) $((Y + 12)) lower
	info $((X + 15)) $((Y + 12))
	d break
	d build $((X + 1)) $((R + 5)) $((X + 1)) $((R + 5)) lower
	ends_lines
	t road $((X + 2)) $((R + 4)) $((X + 3)) $((R + 4))
	ends $((X + 2)) $((R + 5))
	ends $((X + 2)) $((R + 4))
} > "$W/scripts/m2_lines.txt"
# Month 3: spur G's end piece comes back next to the next posed G bus, and the pair's tile the AI bulldozed.
{
	d build $((X + 15)) $((Y + 12)) $((X + 15)) $((Y + 12)) lower
	info $((X + 15)) $((Y + 12))
	d build $((X + 9)) $((Y + 16)) $((X + 9)) $((Y + 16)) lower
	info $((X + 9)) $((Y + 16))
	d break
	t road $X $((R + 5)) $((X + 2)) $((R + 5))
	t road $((X + 1)) $((R + 5)) $((X + 1)) $((R + 6))
	t roadremove $((X + 2)) $((R + 4)) $((X + 3)) $((R + 4))
	ends_lines
} > "$W/scripts/m3_lines.txt"
{
	echo "check_caches"
	echo "peeps_check"
	d count
	scene | grep "info"
	echo "peeps_roadruns buses"
} > "$W/scripts/m4_lines.txt"
month_lines=("" "$(cat "$W/scripts/m1_lines.txt")" "$(cat "$W/scripts/m2_lines.txt")" "$(cat "$W/scripts/m3_lines.txt")" "$(cat "$W/scripts/m4_lines.txt")")
for i in 1 2 3 4; do
	{
		echo "script m$i.txt"
		echo "getdate"
		[ -z "${month_lines[$i]}" ] || printf '%s\n' "${month_lines[$i]}"
		echo "script"
		if [ "$i" -lt 4 ]; then echo "schedule on-next-calendar-month scripts/m$((i + 1)).scr"; else printf 'save diagonal\nquit\n'; fi
	} > "$W/scripts/m$i.scr"
done

(cd "$W" && exec timeout 900 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-5}" -d script=5 > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=
grep -h "DIAG" "$W/run.log" | sed 's/.*DIAG /diagonal: /'
[ "$X" -ge 0 ] || exit 0
[ -f "$W/save/diagonal.sav" ] || { echo "diagonal: no end save"; exit 1; }

# The round trip: load the save, print the same info lines and run a month, checking caches and walk zones.
{
	echo "peeps_drivers waive"
	echo "script load.txt"
	d count
	scene | grep "info"
	echo "script"
	echo "schedule on-next-calendar-month scripts/l1.scr"
} > "$W/scripts/game_start.scr"
{
	echo "script l1.txt"
	echo "getdate"
	echo "check_caches"
	echo "peeps_check"
	echo "script"
	echo "quit"
} > "$W/scripts/l1.scr"
(cd "$W" && exec timeout 600 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/save/diagonal.sav" -d script=5 > load.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=
grep -h "DIAG" "$W/load.log" | sed 's/.*DIAG /diagonal after load: /' | tail -2 || true

failed=0
last_moves=$(grep -h "DIAG moves" "$W/run.log" | tail -1)
[[ "$last_moves" == *"stuck 0"* ]] || { echo "diagonal: FAIL stuck buses"; failed=1; }
# Spur G's buses are lost while its end piece is up, and those bound north over the pair while its tile is gone.
! grep "DIAG lost\|DIAG fail" "$W/run.log" | grep -v "DIAG lost [GL] " | grep -qv "DIAG lost [CDR] [0-9]* in month [23]" \
	|| { echo "diagonal: FAIL a lost bus or a failed build"; failed=1; }
count() { grep -o "$1 [0-9]*" <<< "$last_moves" | grep -o "[0-9]*$" || echo 0; }
for way in "pair 1 from south" "pair 2 from north" "G turned back" "V corner south" "V corner north" "pair turned" \
		"L onto the piece" "L back onto the piece" "M upper" "M lower" "R reversed"; do
	[ "$(count "$way")" -gt 0 ] || { echo "diagonal: FAIL no bus $way"; failed=1; }
done
# Every end that spreads its bend into a straight is driven both ways.
for spread in "A north" "A south" "B north" "B east" "G south" "T north" "T south" "V north" "V south"; do
	for way in in out; do
		[ "$(count "spread $spread $way")" -gt 0 ] || { echo "diagonal: FAIL no bus spread $spread $way"; failed=1; }
	done
done
# A bus turns across the median only at an open end, so none does once the gap is laid again.
[ "$(count "late median turns")" -eq 0 ] || { echo "diagonal: FAIL a bus turned across the median mid-run"; failed=1; }
# A pair is a dual carriageway: each run carries only the way on the driver's right.
for way in "pair 1 from north" "pair 2 from south"; do
	[ "$(count "$way")" -eq 0 ] || { echo "diagonal: FAIL a bus drove $way against the pair's way"; failed=1; }
done
for line in "posed L [0-9]* on the lone" "bulldozed Q in month 2" "bulldozed Q in month 3" "restarted the lone" "posed G" "restarted G" "opened the pair" "held " "released " "reverse B .* ok" "reverse C .* on $((X + 9)),$((Y + 17)) refused" \
		"reverse [CD] .* on $((X + 9)),$((Y + 16)) refused" "reverse [CD] .* on $((X + 10)),$((Y + 17)) refused"; do
	grep -q "DIAG $line" "$W/run.log" || { echo "diagonal: FAIL no '$line' line"; failed=1; }
done
! grep -q "DIAG reverse [CD] .* ok" "$W/run.log" || { echo "diagonal: FAIL a bus reversed on the pair's carriageway"; failed=1; }
# Right-hand traffic: the pair tile drives UPPER_W and LOWER_E, its single tiles LOWER_W (north) and UPPER_E (south).
for want in "$((X + 10)),$((Y + 16)),.*,ways,1032," "$((X + 9)),$((Y + 16)),.*,ways,2048," "$((X + 10)),$((Y + 17)),.*,ways,4,"; do
	grep -q "^diagroad,info,$want" "$W/m4.txt" || { echo "diagonal: FAIL carriageway ways, no info line $want"; failed=1; }
done
grep -q "^diagroad,break,[0-9]" "$W/m2.txt" "$W/m3.txt" || { echo "diagonal: FAIL no breakdown on a piece"; failed=1; }
pieces=$(grep -h "^roadruns pieces" "$W/m4.txt" || true)
echo "diagonal: ${pieces#roadruns }"
[[ "$pieces" == *" 0 outside their half, 0 in no drive state, "* && "$pieces" != "roadruns pieces: 0 "* ]] || { echo "diagonal: FAIL positions on pieces"; failed=1; }
# Every vehicle part on a piece tile stands on the asphalt its sprites draw (half_piece_sprites.py asphalt).
asphalt=$(grep -h "^roadruns asphalt" "$W/m4.txt" || true)
echo "diagonal: ${asphalt#roadruns }"
[[ "$asphalt" == *", 0 off the drawn asphalt"* && "$asphalt" != "roadruns asphalt: 0 "* ]] || { echo "diagonal: FAIL positions off the drawn asphalt"; failed=1; }
# Every vehicle part on a straight's bent half stays on the drawn road (bend_path's band).
bends=$(grep -h "^roadruns bends" "$W/m4.txt" || true)
echo "diagonal: ${bends#roadruns }"
[[ "$bends" == *" 0 off the drawn road" && "$bends" != "roadruns bends: 0 "* ]] || { echo "diagonal: FAIL positions on bent halves"; failed=1; }
# Buses queued behind the held one pass it on the pair, and a semi's parts keep their spacing through each lane change.
[[ "$pieces" == *", 0 on the part ahead"* && "$pieces" != *" 0 overtaking"* ]] || { echo "diagonal: FAIL overtaking on pieces"; failed=1; }
# Run T's buses must cross faster than line S's on the staircase, each way.
last_times=$(grep -h "DIAG times" "$W/run.log" | tail -1)
for way in south north; do
	diag=$(grep -o "T $way [0-9]* runs [0-9]*" <<< "$last_times" | awk '{print $5}')
	stair=$(grep -o "S $way [0-9]* runs [0-9]*" <<< "$last_times" | awk '{print $5}')
	[ -n "$diag" ] && [ -n "$stair" ] && [ "$diag" -lt "$stair" ] || { echo "diagonal: FAIL run T $way ${diag:-?} ticks, staircase ${stair:-?}"; failed=1; }
done
checks_ok=$(cat "$W"/m*.txt "$W"/l1.txt | grep -c "^Peep homes ok" || true)
[ "$checks_ok" -eq 3 ] || { echo "diagonal: FAIL $checks_ok of 3 peeps_check lines ok"; failed=1; }
! cat "$W"/m*.txt "$W"/l1.txt | grep -qi "cache\|desync\|mismatch" || { echo "diagonal: FAIL check_caches"; failed=1; }
diff <(grep "^diagroad,info\|^diagroad,count" "$W/m4.txt") <(grep "^diagroad,info\|^diagroad,count" "$W/load.txt") > "$W/load.diff" || { echo "diagonal: FAIL pieces differ after load, see $W/load.diff"; failed=1; }
[ "$failed" -eq 0 ] && echo "diagonal: all checks ok"
exit "$failed"
