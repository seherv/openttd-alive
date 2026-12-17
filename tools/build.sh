#!/usr/bin/env bash
# build.sh [jgrpp dir]: configures and builds jgrpp with as many ninja jobs as free memory holds, so builds from two
# sessions beside the user's VM never fill RAM and swap (user, 2026-10-23, after a freeze). With no room for one job it
# waits for room, since six sessions each starting one job got the VM killed (2026-11-16). At most 16 jobs Monday to
# Friday, when the user works on this PC. A build of at most 6 files is small (user, 2026-11-17): it can take 2 jobs
# no big build can claim, it runs at nice 10 where a big one runs at 15, and the smallest waiting build starts first.
# A build that started with few jobs takes more as other builds finish (user, 2026-11-17), by the rule a new build
# starts under, and only while no build waits to start.
# Every build process is the OOM killer's first pick, since the kernel took the VM on 2026-11-16.
# BUILD_JOBS overrides the count. BUILD_DIR names another build dir under the source and BUILD_CXX_FLAGS adds compiler
# flags, as the profiling build does (docs/profiling.md).
# With ccache on PATH, worktrees share compiled objects: a build dir takes it when first configured, and BUILD_CCACHE=1
# switches an older one, which recompiles every file once. A ccache build's debug info holds paths relative to the
# source dir, so run gdb from there.
set -euo pipefail

# bash reads a script as it runs, so the body is one function, parsed whole, and an edit cannot reach a running build.
main() {
	src=$(realpath "${1:-$(dirname "$0")/../jgrpp}")
	# A compile job's memory. Most peak under 630 MB and the heaviest at 0.8 to 1.5 GB (2026-11-17).
	job_mb=900
	# Kept free for the desktop and the VM's swings.
	headroom_mb=6000
	# The heaviest file a lone build may take out of the headroom, or a full PC would hold every build forever.
	lone_dip_mb=1500
	# Held back from every big build. The link fits one job and peaks at 0.7 GB (2026-11-17).
	lane_mb=$((2 * job_mb))
	small_max=6
	floor_mb=$((headroom_mb - lone_dip_mb))
	claims=/run/user/$(id -u)/jgrpp-builds
	mkdir -p "$claims"
	# ninja runs one job of its own and one more for each token in this fifo.
	tokens=$claims/tokens.$$
	# A script ended by kill -9 leaves its fifo behind.
	for stale_tokens in "$claims"/tokens.[0-9]*; do
		[[ -e $stale_tokens ]] || continue
		kill -0 "${stale_tokens##*.}" 2>/dev/null || rm -f "$stale_tokens"
	done
	ninja_pid=
	grower_pid=
	cleanup() {
		# Without this a second Ctrl-C ends the script here, with the claim gone and the compilers still up.
		trap '' INT TERM HUP
		# || true, since set -e reaches into the trap, and a kill that finds nothing changes the exit code.
		kill $ninja_pid $grower_pid 2>/dev/null || true
		# The claim stays until ninja has ended its compilers.
		if [[ -n $ninja_pid ]]; then wait "$ninja_pid" 2>/dev/null || true; fi
		rm -f "$claims/$$" "$claims/lane.$$" "$claims/wait.$$" "$tokens"
	}
	trap cleanup EXIT
	trap 'exit 130' INT
	trap 'exit 143' TERM
	trap 'exit 129' HUP

	# nice adds to the caller's level, and sessions already run at 5.
	nice_step() {
		local step=$(($1 - $(nice)))
		echo "$((step > 0 ? step : 0))"
	}

	add_tokens() {
		local count=$1
		while ((count-- > 0)); do printf '+' >&8; done
	}

	sum_live() {
		local total_mb=0 claim claim_mb
		for claim in "$@"; do
			[[ -e $claim ]] || continue
			if ! kill -0 "${claim##*[/.]}" 2>/dev/null; then
				rm -f "$claim"
				continue
			fi
			claim_mb=$(cat "$claim" 2>/dev/null || true)
			total_mb=$((total_mb + ${claim_mb:-0}))
		done
		echo "$total_mb"
	}

	# Prints the PID and compile count of each other build that waits to start.
	waiters() {
		local waiter other_pid waiter_age_s
		for waiter in "$claims"/wait.[0-9]*; do
			[[ -e $waiter ]] || continue
			other_pid=${waiter##*.}
			((other_pid != $$)) || continue
			if ! kill -0 "$other_pid" 2>/dev/null; then
				rm -f "$waiter"
				continue
			fi
			# Waiters rewrite their file at every poll, so an old one belongs to a reused PID.
			waiter_age_s=$(($(date +%s) - $(stat -c %Y "$waiter" 2>/dev/null || echo 0)))
			if ((waiter_age_s > 60)); then
				rm -f "$waiter"
				continue
			fi
			echo "$other_pid $(cat "$waiter" 2>/dev/null || true)"
		done
	}

	# Ties go to the lower PID, so two equal builds never yield to each other.
	behind_smaller() {
		local other_pid other_compiles
		while read -r other_pid other_compiles; do
			other_compiles=${other_compiles:-$compiles}
			if ((other_compiles < compiles || (other_compiles == compiles && other_pid < $$))); then return 0; fi
		done < <(waiters)
		return 1
	}

	# This build's own claim counts in full, as it would against a new build, so a step never takes more than a new
	# build can start with. A waiting build runs nothing yet, so the room is its to take first.
	grow() {
		local claimed_mb free_mb extra_jobs
		# set -e is off in here, since the caller ignores the result, so each step that must hold is checked.
		exec 9>"$claims/lock" || return
		flock 9 || return
		claimed_mb=$(sum_live "$claims"/[0-9]*)
		free_mb=$(awk '/^MemAvailable:/ {print int($2 / 1024)}' /proc/meminfo)
		extra_jobs=$(((free_mb - headroom_mb - claimed_mb - lane_mb) / job_mb))
		extra_jobs=$((extra_jobs > want - jobs ? want - jobs : extra_jobs))
		if ((extra_jobs >= 1)) && [[ -z $(waiters) ]]; then
			if ! echo "$(((jobs + extra_jobs) * job_mb))" > "$claims/$$"; then
				exec 9>&-
				return 1
			fi
			jobs=$((jobs + extra_jobs))
			# The claim now sits inside the budget, so the lane stands again.
			rm -f "$claims/lane.$$"
			add_tokens "$extra_jobs"
			echo "build: now $jobs jobs ($free_mb MB free, $claimed_mb MB claimed by all builds)"
		fi
		exec 9>&-
	}

	cd "$src"
	build_dir=${BUILD_DIR:-build}
	cxx_flags=${BUILD_CXX_FLAGS:-}
	cache_args=()
	ccache=$(command -v ccache || true)
	cmake_cache=$build_dir/CMakeCache.txt
	if [[ -n $ccache ]] && { [[ ! -e $cmake_cache || -n ${BUILD_CCACHE:-} ]] || grep -q '^CMAKE_CXX_COMPILER_LAUNCHER:.*ccache' "$cmake_cache"; }; then
		# base_dir and the prefix map take the worktree's path out of the hash and the object, or no worktree hits another's.
		cache_args=(-DCMAKE_CXX_COMPILER_LAUNCHER="$ccache;base_dir=$src")
		cxx_flags+=" -ffile-prefix-map=$src=."
		echo "build: ccache on"
	fi
	# libbfd's file name changes with every binutils update, and a game linked to the old one no longer starts.
	choom -n 1000 -- nice -n "$(nice_step 15)" cmake -B "$build_dir" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DOPTION_NO_LTO=ON -DCMAKE_LINKER_TYPE=LLD -DCMAKE_DISABLE_FIND_PACKAGE_BFD=TRUE -DCMAKE_CXX_FLAGS="$cxx_flags" "${cache_args[@]}" > /dev/null

	cap=$(nproc)
	if (($(date +%u) <= 5)); then cap=16; fi
	ninja_bin=$(command -v ninja)
	ninja_version=$("$ninja_bin" --version)
	plan=$(NINJA_STATUS='[%f/%t] ' "$ninja_bin" -C "$build_dir" -n)
	compiles=$(grep -c -E '^\[[0-9]+/[0-9]+\] Building ' <<< "$plan" || true)
	# rev.cpp compiles in every build, so a plan with no compile is one this count cannot read. It runs as a big build.
	small=$((compiles >= 1 && compiles <= small_max))
	want=$((compiles >= 1 && compiles < cap ? compiles : cap))
	build_nice=$((small ? 10 : 15))
	poll_s=$((small ? 5 : 20))

	waited_s=0
	while :; do
		# Under the lock, so two builds starting together each see the other's claim.
		exec 9>"$claims/lock"
		flock 9
		claimed_mb=$(sum_live "$claims"/[0-9]*)
		lane_used_mb=$(sum_live "$claims"/lane.[0-9]*)
		free_mb=$(awk '/^MemAvailable:/ {print int($2 / 1024)}' /proc/meminfo)
		in_lane=0
		shuts_lane=0
		budget_jobs=$(((free_mb - headroom_mb - claimed_mb - lane_mb) / job_mb))
		jobs=$((budget_jobs > want ? want : budget_jobs))
		if ((small)); then
			lane_jobs=$(((lane_mb - lane_used_mb) / job_mb))
			# A lane build that just started has not taken its memory yet.
			spare_jobs=$(((free_mb - floor_mb - lane_used_mb) / job_mb))
			lane_jobs=$((lane_jobs > spare_jobs ? spare_jobs : lane_jobs))
			lane_jobs=$((lane_jobs > want ? want : lane_jobs))
			if ((lane_jobs >= 1 && lane_jobs > jobs)); then
				jobs=$lane_jobs
				in_lane=1
			fi
		fi
		# A claim past the budget eats the memory the lane stands on, so it shuts the lane for its run.
		if ((jobs < 1 && claimed_mb == 0 && lane_used_mb == 0 && free_mb >= floor_mb)); then
			jobs=1
			shuts_lane=1
		fi
		if [[ -n ${BUILD_JOBS:-} ]]; then
			jobs=$BUILD_JOBS
			in_lane=0
			shuts_lane=$((jobs > budget_jobs))
			break
		fi
		waiting_for="memory"
		if ((jobs >= 1)) && behind_smaller; then
			jobs=0
			waiting_for="a smaller build"
		fi
		if ((jobs >= 1)); then break; fi
		echo "$compiles" > "$claims/wait.$$"
		exec 9>&-
		if ((waited_s % 60 == 0)); then
			echo "build: waiting for $waiting_for ($free_mb MB free, $claimed_mb MB claimed by other builds)"
		fi
		sleep "$poll_s"
		waited_s=$((waited_s + poll_s))
	done
	claim=$claims/$$
	lane_note=""
	if ((in_lane)); then
		claim=$claims/lane.$$
		lane_note=", small lane"
	fi
	echo "$((jobs * job_mb))" > "$claim"
	if ((shuts_lane)); then echo "$lane_mb" > "$claims/lane.$$"; fi
	rm -f "$claims/wait.$$"
	exec 9>&-
	echo "build: $jobs jobs for $compiles files$lane_note ($free_mb MB free, $claimed_mb MB claimed by other builds)"

	build_nice_step=$(nice_step "$build_nice")
	# A ninja before 1.13, or samurai, ignores the tokens and runs 34 jobs, so it gets a fixed count.
	if ! printf '%s\n' 1.13 "$ninja_version" | sort -V -C; then
		echo "build: ninja $ninja_version takes no tokens, so the job count stays fixed"
		choom -n 1000 -- nice -n "$build_nice_step" "$ninja_bin" -C "$build_dir" -j "$jobs" &
		ninja_pid=$!
	else
		rm -f "$tokens"
		mkfifo "$tokens"
		# Open for both ends, so a write never waits for ninja to read.
		exec 8<> "$tokens"
		add_tokens "$((jobs - 1))"
		# No function or subshell around ninja, so the PID is ninja's own and a signal to it ends its compilers.
		MAKEFLAGS=" -j --jobserver-auth=fifo:$tokens" choom -n 1000 -- nice -n "$build_nice_step" "$ninja_bin" -C "$build_dir" &
		ninja_pid=$!
		if ((jobs < want && !in_lane)) && [[ -z ${BUILD_JOBS:-} ]]; then
			# The sleep outlives this loop by up to 20 s, so it holds no pipe a caller reads to its end.
			while sleep 20 > /dev/null 2>&1 8>&-; do
				# After a kill -9 of the script nothing removes the claim, so the loop must not feed ninja on.
				read -r _ _ _ grower_parent _ < "/proc/$BASHPID/stat"
				((grower_parent == $$ && jobs < want)) || break
				grow || true
			done &
			grower_pid=$!
		fi
	fi
	build_status=0
	wait "$ninja_pid" || build_status=$?
	ninja_pid=
	return "$build_status"
}

main "$@"; exit
