#!/usr/bin/env bash
# freeze.sh <dir> [binary]: keeps a build to test against later, with the English and Spanish language files it was
# built with, and prints the frozen binary's path. A bare copy of the binary picks up a newer build's language file and
# refuses to start. A bare "play" means the repo's play/ from any folder, and swaps the user's play build for this one.
set -euo pipefail
source "$(dirname "$0")/testlib.sh"

PLAY="$ROOT/play"

# Only a build copies a GRF from media/baseset into its baseset, so a freeze between the two would ship the old art.
check_baseset() {
	local build=$1
	local media
	media=$(realpath -m "$build/../media/baseset")
	[ -d "$media" ] || return 0
	local grf built
	for grf in "$media"/*.grf; do
		[ -e "$grf" ] || continue
		built="$build/baseset/$(basename "$grf")"
		if ! cmp -s "$grf" "$built"; then
			echo "$built is older than $grf. Run tools/build.sh first." >&2
			return 1
		fi
	done
}

target="$(realpath -m "$1")"
if [ "$1" = play ] || [ "$1" = play/ ]; then
	target="$PLAY"
fi
if [ "$target" != "$PLAY" ]; then
	freeze_binary "$target" "${2:-}"
	exit 0
fi

binary=$(realpath "${2:-$ROOT/jgrpp/build/openttd}")
check_baseset "$(dirname "$binary")"
freeze_binary "$PLAY/next" "$binary" >/dev/null
version=$("$PLAY/next/bin/openttd" -h 2>&1 | sed -n '1s/^OpenTTD .*-g\([0-9a-f]\+\).*/\1/p' || true)
if [ -z "$version" ]; then
	rm -r -- "$ROOT/play/next"
	echo "$binary does not start, so play/ keeps its build." >&2
	exit 1
fi
# A build's baseset holds no sound or music, so the user's game would run silent without the system's sets.
for audio_set in /usr/share/openttd/baseset/opensfx-*.tar /usr/share/openttd/baseset/openmsx-*; do
	[ -e "$audio_set" ] || continue
	linked="$PLAY/next/bin/baseset/$(basename "$audio_set")"
	[ -e "$linked" ] || ln -s "$audio_set" "$linked"
done
# A running game keeps its open files when the old build moves out under it.
if [ -e "$PLAY/bin" ]; then
	mv "$PLAY/bin" "$PLAY/next/old"
fi
mv "$PLAY/next/bin" "$PLAY/bin"
rm -r -- "$ROOT/play/next"
echo "$version" > "$PLAY/BUILD"
echo "$PLAY/bin/openttd"
# The user's new games read the sets from their own newgrf folder, so a play freeze copies them along.
"$TOOLS/play_sets.sh" >&2
