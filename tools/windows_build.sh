#!/usr/bin/env bash
# windows_build.sh [run id]: builds jgrpp's HEAD for Windows on GitHub Actions in the private repo below, then zips it
# with the play data into play/. A run id skips the push and packages that run. The repo gets a snapshot, since the
# jgrpp clone is shallow. .ottdrev gives it the Linux build's revision, so the two builds join each other's games.
set -euo pipefail
source "$(dirname "$0")/testlib.sh"

REPO=seherv/openttd-alive-windows
JGRPP=$ROOT/jgrpp
BASESET=/usr/share/openttd/baseset
# HTTPS with the gh login, since the SSH agent refuses to sign from a shell with no prompt.
GIT_GH=(git -c credential.helper= -c 'credential.helper=!gh auth git-credential')

work=$(mktemp -d "${TMPDIR:-/tmp}/winbuild.XXXXXX")
trap 'rm -rf "$work"' EXIT

# push_snapshot: commits jgrpp's HEAD over the repo's main and prints the run the push started.
push_snapshot() {
	if [ -n "$(git -C "$JGRPP" status --porcelain --untracked-files=no)" ]; then
		echo "jgrpp has uncommitted changes, commit them first" >&2
		exit 1
	fi
	local macro_hits
	macro_hits=$("$ROOT/tools/windows/macro_names.sh")
	if [ -n "$macro_hits" ]; then
		echo "these header lines use a name windows.h defines as a macro, rename them (docs/tools.md Windows build):" >&2
		echo "$macro_hits" >&2
		exit 1
	fi
	local hash date branch revision
	hash=$(git -C "$JGRPP" rev-parse HEAD)
	date=$(TZ=UTC0 git -C "$JGRPP" show -s --date=format-local:%Y%m%d --format=%cd HEAD)
	branch=$(git -C "$JGRPP" symbolic-ref --short HEAD)
	revision="$date-$branch-g${hash:0:10}"

	local src=$work/src
	"${GIT_GH[@]}" clone -q --depth 1 "https://github.com/$REPO.git" "$src"
	git -C "$src" rm -rq .
	git -C "$JGRPP" archive HEAD | tar -x -C "$src"
	rm -f "$src/.ottdrev-vc" "$src"/.github/workflows/*.yml
	cp "$ROOT/tools/windows/windows.yml" "$src/.github/workflows/"
	printf '%s\t%s\t0\t%s\t0\t0\n' "$revision" "$date" "$hash" > "$src/.ottdrev"
	git -C "$src" add -A -f
	if git -C "$src" diff --cached --quiet; then
		echo "the repo already holds $revision, pass the run id of its build" >&2
		gh run list -R "$REPO" --limit 3 >&2
		exit 1
	fi
	git -C "$src" commit -q -m "Snapshot of jgrpp $branch ${hash:0:10}"
	"${GIT_GH[@]}" -C "$src" push -q origin HEAD:main

	local sha run=""
	sha=$(git -C "$src" rev-parse HEAD)
	for _ in $(seq 30); do
		run=$(gh run list -R "$REPO" --commit "$sha" --json databaseId --jq '.[0].databaseId // empty')
		[ -n "$run" ] && break
		sleep 5
	done
	if [ -z "$run" ]; then
		echo "no run started for $sha" >&2
		exit 1
	fi
	echo "$run"
}

# package <run id>: zips the run's game with OpenGFX, OpenSFX, OpenMSX, the play sets, openttd.cfg and every licence.
package() {
	local run=$1
	local sha revision
	sha=$(gh run view "$run" -R "$REPO" --json headSha --jq .headSha)
	revision=$(gh api "repos/$REPO/contents/.ottdrev?ref=$sha" -H "Accept: application/vnd.github.raw" | cut -f1)

	local pkg=$work/openttd-alive
	gh run download "$run" -R "$REPO" -n openttd-alive-windows-x64 -D "$pkg"
	mkdir -p "$pkg/newgrf" "$pkg/save"
	cp -L "$BASESET"/ogfx*.grf "$BASESET/opengfx.obg" "$BASESET"/opensfx-*.tar "$pkg/baseset/"
	cp -rL "$BASESET"/openmsx-* "$pkg/baseset/"
	# The play build's own copies, since a game only joins with identical NewGRF files.
	cp "$HOME"/.local/share/openttd/newgrf/peeps_*.grf "$HOME"/.local/share/openttd/content_download/newgrf/54540301-ITL_Houses-*.tar "$pkg/newgrf/"
	cp "$HOME/.config/openttd/openttd.cfg" "$ROOT/tools/windows/play.bat" "$pkg/"
	"$ROOT/tools/licences.sh" "$pkg" "${revision##*-g}"
	cat > "$pkg/START HERE.txt" <<-EOF
		openttd-alive, Windows test build $revision

		Unzip anywhere and double-click play.bat. Settings, saves and screenshots stay in this folder,
		so an OpenTTD you already have installed is not touched.

		Windows may warn that the app is unrecognised, since it is not signed. Click "More info", then "Run anyway".

		The Linux play build of the same revision joins this one's games, and the other way round.
		A save from the Linux build goes in the save folder here.

		This is a modified copy of JGR's Patchpack for OpenTTD, free software under the GPL. licences/CREDITS.md names
		who made each part. Ask whoever gave you this build for its complete source code. That offer holds for anyone,
		for at least three years, at no more than the cost of sending it.
	EOF

	local zipfile=$ROOT/play/openttd-alive-windows-${revision##*-g}.zip
	rm -f "$zipfile"
	(cd "$work" && zip -qr -X "$zipfile" openttd-alive)
	echo "$zipfile"
}

run=${1:-}
if [ -z "$run" ]; then
	run=$(push_snapshot)
	echo "building https://github.com/$REPO/actions/runs/$run" >&2
	if ! timeout 2h gh run watch "$run" -R "$REPO" --exit-status --interval 60 > "$work/watch.log"; then
		echo "the build failed: gh run view $run -R $REPO --log-failed" >&2
		exit 1
	fi
fi
package "$run"
