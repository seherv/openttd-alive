#!/usr/bin/env bash
# play_sets.sh: copies each built set that differs from the user's copy in ~/.local/share/openttd/newgrf, after backing
# the old one up to play/old_sets/before-<date>/. A rename puts the new file in place, so a running game keeps reading
# the old file until it loads again. A save made with the old copy loads the new one as compatible while the set's
# min_compatible_version stays.
set -euo pipefail
ROOT="$(dirname "$(cd "$(dirname "$0")" && pwd)")"
PLAY_GRFS="$HOME/.local/share/openttd/newgrf"
BACKUP="$ROOT/play/old_sets/before-$(date +%F)"

built=("$ROOT/industryset/build/peeps_industries.grf" "$ROOT/houseset/build/peeps_houses.grf"
	"$ROOT/vehicleset/build/peeps_road_vehicles.grf" "$ROOT/trainset/build/peeps_trains.grf"
	"$ROOT/shipset/build/peeps_ships.grf" "$ROOT/aircraftset/build/peeps_aircraft.grf"
	"$ROOT/roadset/build/peeps_roads.grf")

for grf in "${built[@]}"; do
	name=$(basename "$grf")
	installed="$PLAY_GRFS/$name"
	if cmp -s "$grf" "$installed"; then
		echo "same    $name"
		continue
	fi
	mkdir -p "$BACKUP"
	# A second copy the same day keeps the first backup, the set from before the day's changes.
	if [ -f "$installed" ] && [ ! -e "$BACKUP/$name" ]; then
		cp -p "$installed" "$BACKUP/$name"
	fi
	cp "$grf" "$PLAY_GRFS/.$name.new"
	mv "$PLAY_GRFS/.$name.new" "$installed"
	echo "copied  $name, built $(date -r "$grf" '+%F %R')"
done
