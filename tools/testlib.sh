# Shared steps for the headless game tests. Source it, do not run it.
TOOLS="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(dirname "$TOOLS")"
# jgrpp-stock is built once, beside the main checkout. A docs worktree has none of its own.
GIT_COMMON_DIR=$(git -C "$ROOT" rev-parse --path-format=absolute --git-common-dir)
STOCK_BINARY="$(dirname "$GIT_COMMON_DIR")/jgrpp-stock/build/openttd"
TESTBASE="$TOOLS/testbase"
DEFAULT_SAVE="$TESTBASE/standing.sav"
# The peeps_* test commands are hidden unless the game starts with this set.
export PEEPS_TEST=1
MARKER=.peeps_test_dir
# Test games run at nice 10, so the user's desktop and work VM come first.
if [ "$(nice)" -lt 10 ]; then renice --priority 10 -p $BASHPID > /dev/null; fi

# fresh_dir <dir>: empties <dir> for a run. Refuses a non-empty dir no test made, such as a kept build or the cwd.
fresh_dir() {
	local dir=$1
	if [ -d "$dir" ] && [ -n "$(ls -A "$dir")" ] && [ ! -f "$dir/$MARKER" ]; then
		echo "refusing to empty $dir: not a test run dir" >&2
		return 1
	fi
	rm -rf "$dir"
	mkdir -p "$dir"
	touch "$dir/$MARKER"
}

# freeze_binary <dir> [binary]: copies the game into <dir>/bin with what it loads from beside itself, so a rebuild
# during the run cannot swap it, and a server and client started apart run the same build.
freeze_binary() {
	local dir=$1
	local binary
	binary=$(realpath "${2:-$ROOT/jgrpp/build/openttd}")
	local build
	build=$(dirname "$binary")
	if [ "$build" = "$(realpath -m "$dir/bin")" ]; then
		echo "$binary"
		return
	fi
	if [ -e "$dir/bin" ]; then
		echo "$dir/bin already exists. Move it aside first, or the copy nests baseset, ai and game in the old ones." >&2
		return 1
	fi
	mkdir -p "$dir/bin/lang"
	cp "$binary" "$dir/bin/openttd"
	cp "$build/lang/english.lng" "$build/lang/spanish.lng" "$dir/bin/lang/"
	# Copied, not linked: baseset holds GRFs the JGR build makes, and a kept build must outlive the build dir.
	for data in baseset ai game; do
		cp -rL "$build/$data" "$dir/bin/$data"
	done
	echo "$dir/bin/openttd"
}

# copy_grfs <dir>...: copies the built sets into each <dir>/newgrf/, all from one copy, so a server and a client load
# identical files. A save that recorded an older build of a set loads this one as a compatible NewGRF. Also runs
# copy_ais, since the standing save's companies run PeepsAI.
copy_grfs() {
	local first=$1
	local dir grf
	local grfs=("$ROOT/industryset/build/peeps_industries.grf" "$ROOT/houseset/build/peeps_houses.grf"
		"$ROOT/roadset/build/peeps_roads.grf" "$ROOT/vehicleset/build/peeps_road_vehicles.grf"
		"$ROOT/trainset/build/peeps_trains.grf" "$ROOT/shipset/build/peeps_ships.grf"
		"$ROOT/aircraftset/build/peeps_aircraft.grf")
	for grf in "${grfs[@]}"; do
		if [ ! -f "$grf" ]; then
			echo "$grf is missing: run make in its set" >&2
			return 1
		fi
	done
	mkdir -p "$first/newgrf"
	cp "${grfs[@]}" "$first/newgrf/"
	for dir in "${@:2}"; do
		mkdir -p "$dir/newgrf"
		cp "$first"/newgrf/*.grf "$dir/newgrf/"
	done
	copy_ais "$@"
}

# copy_ais <dir>...: copies PeepsAI and its libraries into each <dir>/ai/, where a game whose personal dir is <dir> finds
# them.
copy_ais() {
	local dir
	if [ ! -f "$TOOLS/ai/PeepsAI/info.nut" ] || [ ! -d "$TOOLS/ai/library" ]; then
		echo "$TOOLS/ai/PeepsAI or its library is missing" >&2
		return 1
	fi
	for dir in "$@"; do
		mkdir -p "$dir/ai"
		cp -r "$TOOLS/ai/PeepsAI" "$TOOLS/ai/library" "$dir/ai/"
	done
}

# ai_fallback <run log>: whether a save's AI failed to load as saved. A missing AI gets a random one, the stock AIs in
# ~/.local/share/openttd/content_download/ai included, a newer version starts without its save data, and a build
# without ScriptLine kills PeepsAI at its first line call.
ai_fallback() {
	[ -f "$1" ] && grep -q -E "which is no longer available|the index 'AILine" "$1"
}

# grf_missing <run log>: whether the game found a NewGRF the save needs neither as saved nor as a compatible build,
# which pauses the game for good.
grf_missing() {
	[ -f "$1" ] && awk '/not found; checksum/ && !/Compatibility mode on/ { found = 1 } END { exit !found }' "$1"
}

# game_binary <dir>: PEEPS_BINARY when the caller froze one, else a fresh frozen copy of the live build in <dir>.
game_binary() {
	if [ -n "${PEEPS_BINARY:-}" ]; then
		realpath "$PEEPS_BINARY"
	else
		freeze_binary "$1"
	fi
}

# drop_binary <dir>: removes the copy game_binary froze in <dir>, never one the caller passed in.
drop_binary() {
	[ -z "${PEEPS_BINARY:-}" ] && rm -rf "$1/bin"
	return 0
}

# kill_on_exit <pid>...: ends these processes when the script exits or is interrupted. timeout gives the game its own
# process group, so a Ctrl-C in the terminal never reaches it.
kill_on_exit() {
	KILL_ON_EXIT="${KILL_ON_EXIT:-} $*"
	set_kill_trap
}

# kill_hard_on_exit <pid>...: as kill_on_exit, with SIGKILL, for a game under the SDL driver, which answers SIGTERM
# with the quit prompt.
kill_hard_on_exit() {
	KILL_HARD_ON_EXIT="${KILL_HARD_ON_EXIT:-} $*"
	set_kill_trap
}

set_kill_trap() {
	# || true, since set -e reaches into the trap, and a kill that finds nothing would make a passing test exit 2.
	trap 'kill ${KILL_ON_EXIT:-} 2>/dev/null || true; kill -9 ${KILL_HARD_ON_EXIT:-} 2>/dev/null || true' EXIT
	trap 'exit 130' INT TERM
}

# month_scripts <scripts dir> <months> <log lines> <last lines> [steps]: chains m1.scr to m<months>.scr. Each logs
# <log lines> to m<N>.txt, then resets the peeps_info counters, so each month's counters cover the same ticks on a server
# and a client. Each runs the steps for its month, given as "<month> <console line>" lines, and closes a console log
# they left open, since the next month's 'script m<N>.txt' would only close it. The last also runs <last lines>.
month_scripts() {
	local scripts=$1 months=$2 lines=$3 last=$4 steps=${5:-}
	local i
	for i in $(seq 1 "$months"); do
		{
			echo "script m$i.txt"
			printf '%s\n' "$lines"
			echo "script"
			echo "peeps_info reset"
			printf '%s\n' "$steps" | awk -v month="$i" '$1 == month { $1 = ""; sub(/^ /, ""); print; if ($1 == "script") open = !open } END { if (open) print "script" }'
			if [ "$i" -lt "$months" ]; then
				echo "schedule on-next-calendar-month scripts/m$((i + 1)).scr"
			else
				printf '%s\n' "$last"
			fi
		} > "$scripts/m$i.scr"
	done
}

# scene_map <png> [--size N]: writes the heightmap a road test scene starts from, flat and dry at height 3 with the town's pocket
# in the far corner (scene_map.py). World generation then never moves land, water or a town onto the scene. Its
# test.cfg loads it through -g and sets heightmap_height = 15 and, under [economy], max_town_heightlevel = 2.
scene_map() {
	python3 "$TOOLS/scene_map.py" "$@"
}

# log_lines [extra]: the console lines every test logs each month, plus <extra>. companies carries each company's
# money and value, which every vehicle's income reaches.
log_lines() {
	printf 'getdate\npeeps_info\npeeps_check\npeeps_farm check\ncompanies\npeeps_digest\n'
	[ -n "${1:-}" ] && printf '%s\n' "$1"
	return 0
}
