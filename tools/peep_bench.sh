#!/usr/bin/env bash
# peep_bench.sh <work dir> [map bits] [town count setting 0-3]: times 16 game months of the same new map with this
# repo's build, whose peeps come from houses, and with stock JGR. Both run at day length 1, since new games of this
# build default to 76. Prints one line per build, as "peeps: 16.2 s (map 7.1 s, 16 months 9.1 s)", since map
# generation takes most of the gap to stock, then the last month's peeps_info figures.
set -euo pipefail

work="${1:?usage: peep_bench.sh <work dir> [map bits] [town count setting 0-3]}"
map_bits="${2:-10}"
towns="${3:-3}"
source "$(dirname "$0")/testlib.sh"
fresh_dir "$work"

for run in peeps stock; do
	binary="$(realpath "${PEEPS_BINARY:-$ROOT/jgrpp/build/openttd}")"
	[ "$run" = stock ] && binary="$STOCK_BINARY"
	dir="$work/$run"
	mkdir -p "$dir/scripts"
	cat > "$dir/test.cfg" <<CFG
[game_creation]
map_x = $map_bits
map_y = $map_bits
landscape = temperate
starting_year = 1950
[economy]
day_length_factor = 1
[difficulty]
number_towns = $towns
number_industries = 2
[gui]
autosave = off
autosave_interval = 0
CFG
	# game_start.scr runs once generation ends, so the time map.txt was written splits the run.
	printf 'script map.txt\nscript\nschedule on-next-calendar-month scripts/m1.scr\n' > "$dir/scripts/game_start.scr"
	for k in $(seq 1 15); do echo "schedule on-next-calendar-month scripts/m$((k + 1)).scr" > "$dir/scripts/m$k.scr"; done
	printf 'script result.log\npeeps_info\nscript\nquit\n' > "$dir/scripts/m16.scr"
	start=$(date +%s.%N)
	# In the background, since bash runs no trap while a foreground child runs.
	(cd "$dir" && exec timeout 1800 "$binary" -x -c "$dir/test.cfg" -v null:until_exit -s null -m null -g -G 42 > run.log 2>&1) &
	game=$!
	kill_on_exit $game
	status=0
	wait $game || status=$?
	KILL_ON_EXIT=
	end=$(date +%s.%N)
	if [ "$status" -ne 0 ] || [ ! -f "$dir/map.txt" ] || [ ! -f "$dir/result.log" ]; then
		echo "$run: game exit $status before month 16, see $dir/run.log" >&2
		exit 1
	fi
	map_end=$(date -r "$dir/map.txt" +%s.%N)
	awk -v run="$run" -v start="$start" -v map_end="$map_end" -v end="$end" \
		'BEGIN { printf "%s: %.1f s (map %.1f s, 16 months %.1f s)\n", run, end - start, map_end - start, end - map_end }'
	grep -v "Console log" "$dir/result.log" | grep "Peeps:\|work:\|cost:" || true
done
