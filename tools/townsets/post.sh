#!/usr/bin/env bash
# Usage: post.sh <run> <shots: number of towns>. Census of the end save, then screenshots of the largest towns.
set -euo pipefail
# For copy_ais and PEEPS_TEST, which the census commands need.
source "$(dirname "$0")/../testlib.sh"
W="${TOWNSET_WORK:?set TOWNSET_WORK to a work dir holding content_download/newgrf}"
run=$1; shots=${2:-4}
bin="${PEEPS_BINARY:-$ROOT/jgrpp/build/openttd}"
P=$W/$run/post
rm -rf "$P"; mkdir -p "$P/scripts" "$P/save" "$P/content_download/newgrf"
copy_ais "$P"
cp "$W"/content_download/newgrf/*.tar "$P/content_download/newgrf/"
cp "$W/$run/test.cfg" "$P/"; cp "$W/$run/save/end.sav" "$P/save/"
printf 'script census.log\npeeps_houses\nscript\nquit\n' > "$P/scripts/game_start.scr"
(cd "$P" && "$bin" -x -c "$P/test.cfg" -v null:until_exit -s null -m null -g "$P/save/end.sav" > census_run.log 2>&1)
{
	for t in $(grep "^town," "$P/census.log" | sort -t, -k3,3 -n -r | head -n "$shots" | awk -F, '{print $2":"$10":"$11}'); do
		IFS=: read -r id x y <<< "$t"
		printf 'peeps_shot %s %s %s_town%s\n' "$x" "$y" "$run" "$id"
	done
	echo "screenshot minimap ${run}_minimap"
	echo quit
} > "$P/scripts/game_start.scr"
(cd "$P" && DISPLAY=${SPRAWL_DISPLAY:-:77} timeout -k 10 300 "$bin" -x -c "$P/test.cfg" -v sdl -r 1920x1200 -b 32bpp-optimized -s null -m null -g "$P/save/end.sav" > shot_run.log 2>&1)
ls "$P/screenshot"
