#!/usr/bin/env bash
# maps.sh <run dir> <binary> <seed>... : generates one new map per seed and keeps its heightmap, topography and minimap
# screenshots (towns_overview.py draws the towns from the last), its road tiles and green strips for roads.py, its town
# characters for characters.py and the land pass's timing line. WORLD_CFG lines (`<section> <key> <value>`) override the
# user's map settings below. WORLD_DEBUG sets the map debug level (default 1, 2 logs each town's skeleton and strips).
# WORLD_SAVE=1 also saves each map as save/<seed>.sav, and WORLD_CENSUS=1 writes the peeps_roadruns census to
# census<seed>.txt. WORLD_SETS=1 generates with ITL Houses and the project's industry, house and road sets, as the user
# plays them. Screenshots run on the video driver's main loop, which the null driver never drains, so the game runs
# under SDL on the X server WORLD_DISPLAY (default :79, start it first). The script kills the game once its pictures
# and save are written.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"

D=$(realpath -m "$1")
binary=$(realpath -e "$2")
shift 2

fresh_dir "$D"
mkdir -p "$D/scripts" "$D/shots"
# The user's maps (openttd.cfg, DESIGN.md World generation): 1024, hilly, variety very high, smooth, low water, max
# height 30, land borders all round, better roads town layout, driving on the right.
{
	echo "[game_creation]"
	echo "map_x = 10"
	echo "map_y = 10"
	echo "land_generator = 1"
	echo "tgen_smoothness = 1"
	echo "variety = 4"
	echo "water_borders = 0"
	echo "amount_of_rivers = 2"
	echo "landscape = temperate"
	echo "starting_year = 2020"
	echo "[economy]"
	echo "town_layout = 1"
	echo "[vehicle]"
	echo "road_side = right"
	echo "[construction]"
	echo "freeform_edges = true"
	echo "map_edge_mode = 0"
	echo "map_height_limit = 30"
	echo "[difficulty]"
	echo "terrain_type = 2"
	echo "quantity_sea_lakes = 1"
	echo "number_towns = 1"
	echo "industry_density = 4"
	echo "[gui]"
	echo "autosave = off"
} > "$D/base.cfg"
if [ "${WORLD_SETS:-0}" = 1 ]; then
	copy_grfs "$D"
	{
		echo "[newgrf]"
		echo "54540301-itl_houses-2.3.tar/itl_houses-2.3/itl_houses.grf ="
		echo "peeps_industries.grf ="
		echo "peeps_houses.grf ="
		echo "peeps_roads.grf ="
	} >> "$D/base.cfg"
fi

for seed in "$@"; do
	cfg="$D/x$seed.cfg"
	python3 -I - "$D/base.cfg" "$cfg" "${WORLD_CFG:-}" <<'PY'
import configparser, sys
base, out, overrides = sys.argv[1], sys.argv[2], sys.argv[3]
cfg = configparser.ConfigParser(interpolation=None)
cfg.optionxform = str
cfg.read(base)
for line in filter(None, (l.strip() for l in overrides.splitlines())):
	section, key, value = line.split(None, 2)
	if not cfg.has_section(section):
		cfg.add_section(section)
	cfg[section][key] = value
with open(out, "w") as f:
	cfg.write(f)
PY
	{
		echo "screenshot heightmap h$seed"
		echo "screenshot topography t$seed"
		echo "screenshot minimap m$seed"
		echo "script roads$seed.txt"
		echo "peeps_roadtypes list"
		echo "script"
		echo "peeps_regions regions$seed"
		echo "script characters$seed.txt"
		echo "peeps_character list"
		echo "script"
		if [ "${WORLD_CENSUS:-0}" = 1 ]; then
			echo "script census$seed.txt"
			echo "peeps_roadruns census"
			echo "script"
		fi
		[ "${WORLD_SAVE:-0}" = 1 ] && echo "save $seed"
		echo "pause"
	} > "$D/scripts/game_start.scr"
	start=$(date +%s.%N)
	(cd "$D" && DISPLAY=${WORLD_DISPLAY:-:79} PEEPS_TEST=1 exec "$binary" -x -c "$cfg" -G "$seed" -g -d map=${WORLD_DEBUG:-1} -v sdl -s null -m null -r 640x480 > "$D/run$seed.log" 2>&1) &
	game=$!
	kill_hard_on_exit $game
	outputs=("$D/screenshot/h$seed.png" "$D/screenshot/t$seed.png" "$D/screenshot/m$seed.png" "$D/roads$seed.txt" "$D/regions$seed.txt" "$D/characters$seed.txt")
	[ "${WORLD_SAVE:-0}" = 1 ] && outputs+=("$D/save/$seed.sav")
	[ "${WORLD_CENSUS:-0}" = 1 ] && outputs+=("$D/census$seed.txt")
	# Pictures and the save are written while the game runs on, so each is done once its size holds for a second.
	sizes=""
	for tick in $(seq 600); do
		kill -0 $game 2>/dev/null || { echo "seed $seed: the game died, see $D/run$seed.log" >&2; exit 1; }
		now=$(stat -c %s "${outputs[@]}" 2>/dev/null | tr '\n' ' ' || true)
		[ "$(wc -w <<< "$now")" = "${#outputs[@]}" ] && [ "$now" = "$sizes" ] && break
		sizes=$now
		[ "$tick" = 600 ] && { echo "seed $seed: no pictures after 10 minutes, see $D/run$seed.log" >&2; exit 1; }
		sleep 1
	done
	kill -9 $game
	wait $game 2>/dev/null || true
	KILL_HARD_ON_EXIT=""
	mv "$D"/screenshot/h"$seed".png "$D"/screenshot/t"$seed".png "$D"/screenshot/m"$seed".png "$D/shots/"
	mv "$D/roads$seed.txt" "$D/regions$seed.txt" "$D/characters$seed.txt" "$D/shots/"
	[ "${WORLD_CENSUS:-0}" = 1 ] && mv "$D/census$seed.txt" "$D/shots/"
	rm -f "$D/regions$seed.bits"
	echo "seed $seed: $(grep -ho 'Land pass:.*' "$D/run$seed.log" || echo 'no land pass line'), whole run $(printf '%.1f' "$(echo "$(date +%s.%N) - $start" | bc)") s"
done
