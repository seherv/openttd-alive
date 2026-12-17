#!/usr/bin/env bash
# Usage: junctions.sh <work dir> <binary>. Lays every junction on a diagonal (DESIGN.md Diagonal roads, Junctions) on the
# flat 256x256 scene map headless, from junction_scene.py: a straight ending on a diagonal, a diagonal ending on a
# straight and a straight crossing one, for X and Y straights, a diagonal T and two diagonals crossing. One copy is laid
# pieces first and gets a bus between each pair of arms (JunctionShow), so every turn is driven both ways. The other is
# laid straights first, must read the same, and has each element taken up and laid again, then the tile bulldozed. Rows
# of cases follow: what a junction refuses, owners, the asked road type and the shapes kept across a joint, each result
# checked from expect.txt. The AI turns buses back on junction tiles and builds or removes a stop beyond a bend as a bus
# drives it. Runs 4 months and checks trips, stuck buses, positions on pieces, no jump at a joint or on pieces, caches.
set -euo pipefail
source "$(dirname "$0")/../../testlib.sh"
here=$(cd "$(dirname "$0")" && pwd)
W=$(realpath -m "${1:?work dir}")
binary=$(realpath "${2:?binary}")
X=40
Y=60

fresh_dir "$W"
mkdir -p "$W/scripts" "$W/save" "$W/ai" "$W/newgrf" "$W/scene"
copy_grfs "$W"
cp "$(dirname "$binary")"/ai/compat_*.nut "$W/ai/"
cp -r "$here/JunctionShow" "$W/ai/"
python3 "$here/junction_scene.py" "$X" "$Y" "$W/scene"
cp "$W/scene/scene.nut" "$W/ai/JunctionShow/"
# Lit junctions also run a semi through each block, so a long vehicle waits on a scene's arm. SEMI=1 sends it unlit too.
echo "LONG <- $([ -n "${LIGHTS:-}${SEMI:-}" ] && echo true || echo false);" >> "$W/ai/JunctionShow/scene.nut"
# SEMI_TURNS=N turns the semi back up to N times, at every joint it passes, to break a long vehicle at a turn back.
echo "SEMI_TURNS <- ${SEMI_TURNS:-6};" >> "$W/ai/JunctionShow/scene.nut"
# MIXED_BUSES=1 builds the buses from every passenger model in turn, and a van beside each semi, for each lit arm's spread of held fronts (armsover).
echo "MIXED_BUSES <- $([ -n "${MIXED_BUSES:-}" ] && echo true || echo false);" >> "$W/ai/JunctionShow/scene.nut"
# TURN_HOLD=N stops the semi N ticks after each turn back for 500, so its parts stall mid-turn as at a red light.
echo "TURN_HOLD <- ${TURN_HOLD:--1};" >> "$W/ai/JunctionShow/scene.nut"
# The lit zebras' tiles take no stalled bus, which would stand inside a lit tile for 500 ticks.
zebra_tiles=$( (echo "75,71"; cut -d' ' -f1 "$W/scene/zebras.txt") | sed 's/^/[/; s/$/]/' | paste -sd, -)
echo "NO_STALL <- [$zebra_tiles];" >> "$W/ai/JunctionShow/scene.nut"
# A bus turned back on a lit tile crosses every move, so lit junctions keep their buses driving through, unless
# LIGHT_JOINTS=1 asks for the turn-backs under lights too.
[ -z "${LIGHTS:-}" ] || [ -n "${LIGHT_JOINTS:-}" ] || sed -i 's/^JOINTS <- .*/JOINTS <- [];/' "$W/ai/JunctionShow/scene.nut"
# TURN_TILES="x,y x,y" turns them back on entering those tiles instead, so a turn lands on the tile after, as a piece.
if [ -n "${TURN_TILES:-}" ]; then
	turn_list=""
	for tile in $TURN_TILES; do turn_list+="${turn_list:+, }[${tile/,/, }]"; done
	sed -i "s/^JOINTS <- .*/JOINTS <- [$turn_list];/" "$W/ai/JunctionShow/scene.nut"
fi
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
competitor_speed = 4
infinite_money = true
[economy]
day_length_factor = 1
max_town_heightlevel = 2
[vehicle]
never_expire_vehicles = true
road_side = ${ROAD_SIDE:-right}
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
	echo "start_ai JunctionShow"
	echo "peeps_drivers waive"
	# The scene lays its junctions a piece at a time, and its cases are lone pieces on a straight, dead pieces in play.
	echo "peeps_diagroad nubs keep"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$W/scripts/game_start.scr"

# LIGHTS=1 lights every driven junction tile that takes a light, with the buses running through them. A zebra goes on
# the diagonal-on-straight's arm first, one tile past the tile its scene holds on, so that scene leaves too little room
# for the longest vehicle and lighting it is refused, and one on bent_zebra's B past its bend, so lighting that scene is
# refused. A laid copy's lone mixed tile is lit
# and then turned into a scene by laying its partner piece again.
lights_lines() {
	echo "peeps_lights 1 75 71"
	echo "peeps_lights presser 75 71 400"
	while read -r tile _; do
		echo "peeps_lights 1 ${tile/,/ }"
		echo "peeps_lights presser ${tile/,/ } 400"
	done < "$W/scene/zebras.txt"
	while read -r _ driven_a driven_b _; do
		for tile in "$driven_a" "$driven_b"; do
			echo "peeps_lights 1 ${tile/,/ }"
			echo "peeps_lights presser ${tile/,/ } 500"
		done
	done < "$W/scene/pairs.txt"
	# A stock lit T on the mixed straight's road, between its west stop and J, for buses held at both kinds side by side.
	echo "peeps_motorway try road 70 71 70 73"
	echo "peeps_lights 1 70 71"
	echo "peeps_lights presser 70 71 500"
	echo "peeps_diagroad remove 50 115 50 115 lower"
	echo "peeps_lights 1 51 115"
	echo "peeps_diagroad build 50 115 50 115 lower"
	echo "peeps_lights list"
	echo "peeps_lights reset"
	echo "peeps_walkzone stale"
}
# The lights taken out again with buses waiting and inside, then the zones read against a fresh flood. The save before
# holds buses waiting mid-tile, for a sync test to join.
unlight_lines() {
	echo "peeps_lights list"
	echo "save junctions_lit"
	while read -r _ driven_a driven_b _; do
		echo "peeps_lights 1 ${driven_a/,/ } remove"
		echo "peeps_lights 1 ${driven_b/,/ } remove"
	done < "$W/scene/pairs.txt"
	echo "peeps_lights 1 70 71 remove"
	echo "peeps_lights 1 75 71 remove"
	while read -r tile _; do echo "peeps_lights 1 ${tile/,/ } remove"; done < "$W/scene/zebras.txt"
	echo "peeps_lights 1 51 115 remove"
	echo "peeps_walkzone stale"
}
# Through months 2 and 3 the first set's lights go dark and light again by turns, round the buses a dark scene let
# past its lines, which ask at J's edge (edgewaits). Month 4 stops it and lights them all again. The zebra at 75,71 on
# diag_on_straight_x's arm is not pressed meanwhile: a light built round moving traffic strands the queue the zebra let
# on, and a walk turn would give up on it, as it does when a player lights a jam.
# RELIGHT=0 leaves them lit, for a speed bench: how often they relight follows the run's trajectory.
relight_lines() {
	echo "peeps_lights presser 75 71 $([ "$1" = 0 ] && echo 400 || echo 0)"
	while read -r _ driven_a driven_b _; do
		for tile in "$driven_a" "$driven_b"; do
			echo "peeps_lights relighter 1 ${tile/,/ } $1"
			[ "$1" != 0 ] || echo "peeps_lights 1 ${tile/,/ }"
		done
	done < "$W/scene/pairs.txt"
}
# BENT_TRAMS=line lays tram from bent_one's lit tile through B, the bent straight its NW arm holds on, out to the arm's
# stop, so B's tram runs straight through. BENT_TRAMS=stop also builds a drive-through stop on B over it.
bent_tram_lines() {
	local lit x y
	read -r _ lit _ < <(grep "^bent_one " "$W/scene/pairs.txt")
	x=${lit%,*}
	y=${lit#*,}
	echo "peeps_motorway try tram $x $y $x $((y - 3))"
	[ "$BENT_TRAMS" != stop ] || echo "peeps_motorway try stop $x $((y - 1)) $x $((y - 2))"
	echo "peeps_motorway info $x $((y - 1))"
}
month_lines() {
	case "$1" in
		1)
			cat "$W/scene/build_lines.txt" "$W/scene/info_lines.txt"
			[ -z "${BENT_TRAMS:-}" ] || bent_tram_lines
			echo "peeps_roadruns buses 30000 1"
			[ -z "${LIGHTS:-}" ] || lights_lines
			;;
		2)
			[ -z "${LIGHTS:-}" ] || echo "peeps_lights list"
			cat "$W/scene/change_lines.txt"
			[ -z "${LIGHTS:-}" ] || { echo "peeps_lights list"; [ "${RELIGHT:-1}" = 0 ] || relight_lines 150; }
			;;
		4)
			cat "$W/scene/info_lines.txt"
			echo "check_caches"
			echo "peeps_check"
			echo "peeps_roadruns buses"
			echo "peeps_uturns"
			[ -z "${LIGHTS:-}" ] || { echo "peeps_lights armgaps"; relight_lines 0; unlight_lines; }
			;;
	esac
}
for i in 1 2 3 4; do
	{
		echo "script m$i.txt"
		echo "getdate"
		month_lines "$i"
		echo "script"
		if [ "$i" -lt 4 ]; then echo "schedule on-next-calendar-month scripts/m$((i + 1)).scr"; else printf 'save junctions\nquit\n'; fi
	} > "$W/scripts/m$i.scr"
done

(cd "$W" && exec timeout 900 "$binary" -x -c "$W/test.cfg" -v null:until_exit -s null -m null -g "$W/scene_map.png" -G "${SEED:-5}" -d script=5 > run.log 2>&1) &
game=$!
kill_on_exit $game
wait $game
KILL_ON_EXIT=

failed=0
{ grep -h "JNCT \(fail\|stuck\|buses\)" "$W/run.log" || true; } | sed 's/.*JNCT /junctions: /' | head -20
! grep -q "JNCT fail\|JNCT stuck" "$W/run.log" || { echo "junctions: FAIL a failed build or a stuck bus"; failed=1; }
last_trips=$(grep -h "JNCT trips" "$W/run.log" | tail -1 | sed 's/.*JNCT trips //')
[ -n "$last_trips" ] || { echo "junctions: FAIL no trips line"; failed=1; }
# A bus counts a trip at each stop it reaches, the first from its depot, so 3 means it drove both ways.
for entry in $last_trips; do
	name=${entry%=*}
	trips=${entry#*=}
	# A semi turned back every 300 ticks (SEMI_TURNS over 6) spends its months turning, so only its parts staying whole counts.
	[[ "$name" == *:semi && "${SEMI_TURNS:-6}" -gt 6 ]] && continue
	[ "$trips" -ge 3 ] || { echo "junctions: FAIL $name made $trips trips"; failed=1; }
done
echo "junctions: trips $last_trips"
# Each block laid straights first reads as the one laid pieces first.
while read -r name driven_a driven_b laid_a laid_b; do
	for pair in "$driven_a $laid_a" "$driven_b $laid_b"; do
		set -- $pair
		want=$(grep -h "^diagroad,info,${1/,/,}," "$W/m1.txt" | head -1 | cut -d, -f5-16)
		got=$(grep -h "^diagroad,info,${2/,/,}," "$W/m1.txt" | head -1 | cut -d, -f5-16)
		[ -n "$want" ] && [ "$want" == "$got" ] || { echo "junctions: FAIL $name $1 reads '$want', laid the other way $2 reads '$got'"; failed=1; }
	done
done < "$W/scene/pairs.txt"
# Each bent block's B draws its own crosswalk past the bend, none when bent twice, or the joint's, read before any light.
while read -r tile want; do
	got=$(grep -h "^diagroad,info,$tile," "$W/m1.txt" | head -1 | sed -n 's/.*,crosswalks,//p')
	[ "$got" == "$want" ] || { echo "junctions: FAIL B at $tile draws crosswalks '$got', not $want"; failed=1; }
done < "$W/scene/crosswalks.txt"
# Each case's command prints its result line, which must say ok, or refused with the error's words: "refused|words".
while IFS=$'\t' read -r prefix want; do
	got=$(grep -h -F "$prefix" "$W/m1.txt" | head -1)
	result=${got#"$prefix"}
	status=${want%%|*}
	words=${want#"$status"}
	words=${words#|}
	[[ "$got" == "$prefix"* && ",$result" == *",$status"* && "$result" == *"$words"* ]] || { echo "junctions: FAIL case $prefix wants '$want', got '$got'"; failed=1; }
done < "$W/scene/expect.txt"
grep -q ",roadcast,1" "$W/m1.txt" || { echo "junctions: FAIL no tile reads a junction's road cast"; failed=1; }
grep -q ",roadcast,1,trees" "$W/m1.txt" || { echo "junctions: FAIL laying a junction cleared the trees on A"; failed=1; }
# A straight onto a piece costs the road bits it adds, as the same drag onto a stock half road does.
cost_of() { grep -h -B1 -F "motorway,try,roadcost,$1," "$W/m1.txt" | head -1 | sed 's/.*spent,//'; }
read -r on_piece on_street plain across_street across_road < <(sed -n 's/^motorway,try,roadcost,\([0-9]*,[0-9]*\),.*/\1/p' "$W/m1.txt" | while read -r at; do cost_of "$at"; done | tr '\n' ' ') || true
echo "junctions: straight costs onto a piece $on_piece, onto Street pieces $on_street, plain $plain, across Street $across_street, across Road $across_road"
[ -n "$plain" ] && [ "$on_piece" == "$plain" ] && [ "$on_street" == "$plain" ] || { echo "junctions: FAIL straight onto a piece costs $on_piece, plain $plain"; failed=1; }
[ -n "$across_road" ] && [ "$across_street" == "$across_road" ] || { echo "junctions: FAIL Road across Street pieces costs $across_street, across Road $across_road"; failed=1; }
grep -q "JNCT join ok" "$W/run.log" || { echo "junctions: FAIL $(grep -h "JNCT join" "$W/run.log" | sed 's/.*JNCT //')"; failed=1; }
# Turns back at a joint, by element: each kind driven, and no jump driven or in the tables.
joint=$(grep -h "^jointturns," "$W/m4.txt" || true)
echo "junctions: $joint"
IFS=, read -r _ _ straight _ piece _ v _ jumps _ tables _ table_jumps _ piece_jumps _ hops <<< "$joint"
# Lit junctions keep their buses driving through, so only the tables show turns back there.
[ -n "${LIGHTS:-}" ] || { [ "${straight:-0}" -gt 0 ] && [ "${piece:-0}" -gt 0 ] && [ "${v:-0}" -gt 0 ]; } || turns_missing=1
[ -z "${turns_missing:-}" ] && [ "$jumps" == 0 ] && [ "${tables:-0}" -gt 0 ] && [ "$table_jumps" == 0 ] \
	|| { echo "junctions: FAIL turns back at a joint"; failed=1; }
# A stop built or removed on the straight a bend runs into while a bus is on the bend re-seats it with no jump. A part
# near the edge where the old and new end's lanes part hops over to the new lane, at most once per change.
bend_stops=$(grep -h "JNCT bend stops" "$W/run.log" | tail -1 | sed 's/.*JNCT bend stops //')
echo "junctions: bend stops built or removed under a bus ${bend_stops:-none}, steps over a unit on pieces ${piece_jumps:-none}, hops after a re-seat ${hops:-none}"
[ "${bend_stops:-0}" -gt 0 ] && [ "$piece_jumps" == 0 ] && [ -n "$hops" ] && [ "$hops" -le "$bend_stops" ] \
	|| { echo "junctions: FAIL jumps on pieces"; failed=1; }
# Each refused change leaves its tile's pieces and road bits as they were.
while read -r tile want; do
	got=$(grep -h "^diagroad,info,$tile," "$W/m1.txt" | head -1 | cut -d, -f6,8)
	[ "$got" == "$want" ] || { echo "junctions: FAIL refused case at $tile holds pieces,bits $got, not $want"; failed=1; }
done < "$W/scene/refused.txt"
pieces=$(grep -h "^roadruns pieces" "$W/m4.txt" || true)
echo "junctions: ${pieces#roadruns }"
[[ "$pieces" == *" 0 outside their half, 0 in no drive state, "* && "$pieces" != "roadruns pieces: 0 "* ]] || { echo "junctions: FAIL positions on pieces"; failed=1; }
# Every vehicle part on a piece tile stands on the asphalt its sprites draw (half_piece_sprites.py asphalt).
asphalt=$(grep -h "^roadruns asphalt" "$W/m4.txt" || true)
echo "junctions: ${asphalt#roadruns }"
[[ "$asphalt" == *", 0 off the drawn asphalt"* && "$asphalt" != "roadruns asphalt: 0 "* ]] || { echo "junctions: FAIL positions off the drawn asphalt"; failed=1; }
grep -q "^Peep homes ok" "$W/m4.txt" || { echo "junctions: FAIL peeps_check"; failed=1; }
! grep -qi "cache\|desync\|mismatch" "$W/m4.txt" || { echo "junctions: FAIL check_caches"; failed=1; }
if [ -n "${LIGHTS:-}" ]; then
	grep -h "^lights,[0-9]" "$W/m1.txt" | sed 's/^/junctions: /'
	# The scene lit after its arm's zebra still lit three months on, and the lone tile lit before its partner piece came
	# back still lit a month on, past every shape check. Month 2 clears that tile, which drops its light in the same command.
	lone_before=$(sed -n '1,/^diagroad,/p' "$W/m2.txt")
	lone_after=$(tac "$W/m2.txt" | sed -n '1,/^lights,count,/p')
	steps=$(sed -n '/^lights,75,71,build/,$p' "$W/m1.txt" | grep "^lights,75,71,build\|^lights,72,71,build\|^diagroad,remove,50,115\|^lights,51,115,build\|^diagroad,build,50,115" || true)
	order=$(cut -d, -f1-3 <<< "$steps" | tr '\n' ' ')
	[ "$order" == "lights,75,71 lights,72,71 diagroad,remove,50 lights,51,115 diagroad,build,50 " ] && ! grep -v "^lights,72,71," <<< "$steps" | grep -qv ",ok$" \
		&& grep -q "^lights,72,71,build,refused,.*longest vehicles" <<< "$steps" && ! grep -q "^light,72,71," "$W/m4.txt" \
		&& grep -q "^light,75,71," "$W/m4.txt" && grep -q "^light,51,115," <<< "$lone_before" \
		&& ! grep -q "^light,51,115," <<< "$lone_after" && ! grep -q "^light,51,115," "$W/m4.txt" \
		|| { echo "junctions: FAIL zebra first or lone tile made a scene: $order"; failed=1; }
	# The zebra on B past the bend is built beside its unlit scene, which then cannot be lit.
	while read -r zebra scene; do
		grep -q "^lights,$zebra,build,ok" "$W/m1.txt" && grep -q "^lights,$scene,build,refused" "$W/m1.txt" && grep -q "^light,$zebra," "$W/m4.txt" \
			|| { echo "junctions: FAIL zebra past the bend at $zebra or its scene $scene"; failed=1; }
	done < "$W/scene/zebras.txt"
	exit_holds=$(grep -h "JNCT exit holds" "$W/run.log" | tail -1 | sed 's/.*JNCT exit holds //')
	echo "junctions: vehicles stopped on an arm to fill a lane out ${exit_holds:-none}"
	[ "${exit_holds:-0}" -gt 0 ] || { echo "junctions: FAIL no lane out filled"; failed=1; }
	counts=$(grep -h "^lights,count," "$W/m4.txt" || true)
	echo "junctions: $counts"
	grep -h "^light," "$W/m4.txt" | sed 's/^/junctions: /'
	grep -h "^lights,armgap," "$W/m4.txt" | sed 's/^/junctions: /' || true
	grep -h "^walkstale,stations" "$W/m1.txt" "$W/m4.txt" | sed 's/^/junctions: /'
	! grep -h "^walkstale,stations" "$W/m1.txt" "$W/m4.txt" | grep -qv ",differ 0," || { echo "junctions: FAIL zones differ from a fresh flood"; failed=1; }
	[ "$(grep -hc "^walkstale,stations" "$W/m1.txt" "$W/m4.txt" | paste -sd+ | bc)" -eq 2 ] || { echo "junctions: FAIL walkstale missing"; failed=1; }
	# Vehicles must have been let in and held, so an inert scene light cannot pass. A front held on red stands at most one drive
	# step (1.41 units) before its scene line, facing its lane (turnheld), never with its drawn front over the bar (overbar, edgebar).
	# Each arm's held fronts, of every model, stand within one drive step of the same gap to the bar (armsover).
	[[ "$counts" == *",conflicts,0,"* && "$counts" == *",stopped,0,"* && "$counts" == *",backstops,0,"* && "$counts" == *",walkinside,0,"* \
		&& "$counts" == *",lineoff,0,"* && "$counts" == *",overbar,0,"* && "$counts" == *",turnheld,0,"* && "$counts" == *",edgebar,0,"* && "$counts" == *",armsover,0,"* \
		&& "$counts" != "lights,count,0,"* && "$counts" != *",walks,0,presses,0,"* && "$counts" != *",entries,0,"* \
		&& "$counts" == *",giveups,0,"* && "$counts" != *",holds,0,"* && "$counts" != *",edgewaits,0" ]] || { echo "junctions: FAIL lit junctions"; failed=1; }
fi
[ "$failed" -eq 0 ] && echo "junctions: all checks ok"
exit "$failed"
