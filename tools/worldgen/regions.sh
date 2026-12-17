#!/usr/bin/env bash
# regions.sh <run dir> <binary> <save>... : loads each save headless, plays to the next month so peeps move in and
# every industry has a crew, and writes `peeps_regions` (the industry region map, industries and station rings) to
# <run dir>/<save name>.bits and .txt for regions.py. Run it with the new build on old saves too. The dump reads the
# regions from the land, so it classifies industries an older build placed.
set -euo pipefail
source "$(dirname "$0")/../testlib.sh"

D=$(realpath -m "$1")
binary=$(realpath -e "$2")
shift 2

fresh_dir "$D"
mkdir -p "$D/scripts" "$D/save"
copy_grfs "$D"
printf '[gui]\nautosave = off\n' > "$D/x.cfg"

for save in "$@"; do
	name=$(basename "$save" .sav)
	cp "$save" "$D/save/$name.sav"
	echo "schedule on-next-calendar-month scripts/dump.scr" > "$D/scripts/game_start.scr"
	printf 'peeps_regions %s\nquit\n' "$D/$name" > "$D/scripts/dump.scr"
	(cd "$D" && PEEPS_TEST=1 exec timeout 600 "$binary" -x -c "$D/x.cfg" -g "$D/save/$name.sav" -v null:until_exit -s null -m null > "$D/run-$name.log" 2>&1) || true
	[ -f "$D/$name.txt" ] || { echo "$name: no dump, see $D/run-$name.log" >&2; exit 1; }
	rm "$D/save/$name.sav"
	echo "$name: $(grep -c '^industry' "$D/$name.txt") industries, $(grep -c '^ring' "$D/$name.txt") station rings"
done
