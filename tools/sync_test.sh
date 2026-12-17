#!/usr/bin/env bash
# sync_test.sh <run dir> [months] [day length] [save]: a dedicated server plays the standard save, or <save>, and a
# client joins it, which also tests save and load, since the client starts from the server's save. Both log the
# log_lines set (testlib.sh) and SYNC_LOG lines each month. SYNC_START lines run on the server before the client
# joins. SYNC_STEPS lines ("<month> <console line>") run on both sides at the top of their month, so they suit console
# commands that change state only where they run, never commands that go through the network. Fails on a desync, a late
# join, a broken check or a state line that differs between the sides. The server runs in real time until the client
# joined and caught up, then at 20 times that, about 3 s a month at day length 1. PEEPS_BINARY picks a frozen game, else
# it freezes the live build. SYNC_JOIN names the human company the client joins, numbered from 1 as in the companies
# list, else it starts a new one. In a company the save holds, the client runs what only a company's own client runs,
# such as its acceptance news, which the dedicated server never does. The server refuses a client into an AI's company.
# SYNC_CLIENT_DISPLAY (an X display such as :84) runs the client with the SDL driver there at SYNC_CLIENT_SIZE (default
# 1920x1200), so the drawing code runs beside the sync, and grabs its screen every SYNC_CLIENT_SHOT seconds (default 30)
# to <run dir>/client/shots/. Such a run stays in real time, since the shots are timed in seconds. SYNC_CLIENT_STEPS
# lines ("<month> <console line>") run on the client alone after SYNC_STEPS, for local commands such as scrollto and
# zoomto. SYNC_AIS lists AI folders a scene's save runs beside PeepsAI.
set -euo pipefail
source "$(dirname "$0")/testlib.sh"

D=$(realpath -m "$1")
MONTHS=${2:-20}
DAY_LENGTH=${3:-1}
SAVE=$(realpath -e "${4:-$DEFAULT_SAVE}")
if [ "$MONTHS" -lt 2 ]; then
	echo "a sync test needs at least 2 months, the first is the join" >&2
	exit 1
fi
if [ -n "${SYNC_CLIENT_DISPLAY:-}" ] && ! DISPLAY=$SYNC_CLIENT_DISPLAY xset q > /dev/null 2>&1; then
	echo "sync: no X server answers on $SYNC_CLIENT_DISPLAY for the client" >&2
	exit 1
fi

# claim_port: sets port to one no other test holds, locked until this test's games exit. The game listens with
# SO_REUSEPORT, so a second server on a taken port listens too, and the kernel hands each join to either one.
claim_port() {
	local candidate
	for candidate in $(seq 4180 4399); do
		exec {port_lock}>"/tmp/peeps_sync_port_$candidate.lock"
		if flock -n "$port_lock" && ! ss -Hltn "sport = :$candidate" | grep -q .; then
			port=$candidate
			return
		fi
		exec {port_lock}>&-
	done
	return 1
}

# listening <port> <timeout pid>: whether the game under this timeout listens on the port, not another test's server.
listening() {
	local pid
	for pid in $(ss -Hltnp "sport = :$1" | grep -o 'pid=[0-9]*' | cut -d= -f2); do
		[ "$(ps -o ppid= -p "$pid" | tr -d ' ')" = "$2" ] && return 0
	done
	return 1
}

fresh_dir "$D"
copy_grfs "$D/server" "$D/client"
# A scene's save runs its own AI, such as tools/platform/Platform, which every side needs to load the save as saved.
for ai in ${SYNC_AIS:-}; do
	cp -r "$ai" "$D/server/ai/"
	cp -r "$ai" "$D/client/ai/"
done
binary=$(game_binary "$D")
if ! claim_port; then
	echo "sync: every port from 4180 to 4399 is taken by another test or program" >&2
	drop_binary "$D"
	exit 1
fi
log=$(log_lines "${SYNC_LOG:-}")

for side in server client; do
	mkdir -p "$D/$side/scripts" "$D/$side/save"
	cp "$TESTBASE/x.cfg" "$D/$side/x.cfg"
	cat >> "$D/$side/x.cfg" <<CFG
[network]
client_name = $side
server_name = peeps
server_port = $port
server_game_type = local
pause_on_join = false
max_join_time = 2000
max_lag_time = 32000
use_relay_service = never
participate_survey = no
CFG
done
# The server logs one month past the client, so the client's last month is in before the server quits.
month_scripts "$D/server/scripts" "$((MONTHS + 1))" "$log" "quit" "${SYNC_STEPS:-}"
month_scripts "$D/client/scripts" "$MONTHS" "$log" "" "${SYNC_STEPS:-}"$'\n'"${SYNC_CLIENT_STEPS:-}"
{
	echo "setting economy.day_length_factor $DAY_LENGTH"
	[ -n "${SYNC_START:-}" ] && printf '%s\n' "$SYNC_START"
	echo "schedule on-next-calendar-month scripts/m1.scr"
} > "$D/server/scripts/game_start.scr"
echo "schedule on-next-calendar-month scripts/m1.scr" > "$D/client/scripts/on_client.scr"
# The server runs this once the client caught up, so the join itself stays in real time. At 20 times real time the
# client keeps up with room to spare, and the long lag limit above keeps a busy PC from dropping it.
if [ -z "${SYNC_CLIENT_DISPLAY:-}" ]; then
	echo "peeps_speed 2000" > "$D/server/scripts/on_server_connect.scr"
fi

limit=$(( (MONTHS + 2) * 120 * DAY_LENGTH + 300 ))
# exec, so each PID is timeout itself and not a subshell.
(cd "$D/server" && exec timeout "$limit" "$binary" -d grf=1 -D "127.0.0.1:$port" -c "$D/server/x.cfg" -g "$SAVE" > "$D/server/run.log" 2>&1) &
server=$!
kill_on_exit $server
# The server keeps running without networking when its port is taken, so wait for this test's game to listen.
for _ in $(seq 1 120); do
	listening "$port" "$server" && break
	kill -0 $server 2>/dev/null || break
	sleep 1
done
if ! listening "$port" "$server"; then
	echo "sync: the server never listened on port $port, see $D/server/run.log" >&2
	drop_binary "$D"
	exit 1
fi
if ai_fallback "$D/server/run.log"; then
	echo "sync: the save's AI did not load as saved, see $D/server/run.log" >&2
	drop_binary "$D"
	exit 1
fi
if grf_missing "$D/server/run.log"; then
	echo "sync: a NewGRF of $SAVE is missing, see $D/server/run.log" >&2
	drop_binary "$D"
	exit 1
fi
join=${SYNC_JOIN:+#$SYNC_JOIN}
shooter=
if [ -n "${SYNC_CLIENT_DISPLAY:-}" ]; then
	# No timeout, which would pass its SIGTERM on to the quit prompt. The game ends with the server, by SIGKILL.
	(cd "$D/client" && DISPLAY=$SYNC_CLIENT_DISPLAY exec "$binary" -c "$D/client/x.cfg" -n "127.0.0.1:$port$join" -v sdl -r "${SYNC_CLIENT_SIZE:-1920x1200}" -s null -m null > "$D/client/run.log" 2>&1) &
	client=$!
	kill_hard_on_exit $client
	mkdir -p "$D/client/shots"
	# Also the client's watchdog. It ends the client past the server's limit if this script dies without its trap.
	(
		every=${SYNC_CLIENT_SHOT:-30}
		nap=
		trap 'kill $nap 2>/dev/null; exit 0' TERM
		shot=0
		while kill -0 $client 2>/dev/null; do
			sleep "$every" &
			nap=$!
			wait $nap
			shot=$((shot + 1))
			DISPLAY=$SYNC_CLIENT_DISPLAY import -window root "$D/client/shots/$(printf '%03d' $shot).png" || true
			[ $((shot * every)) -ge "$limit" ] && kill -9 $client
		done
	) > /dev/null 2>&1 &
	shooter=$!
	kill_on_exit $shooter
else
	(cd "$D/client" && exec timeout "$limit" "$binary" -c "$D/client/x.cfg" -n "127.0.0.1:$port$join" -v null:until_exit -s null -m null > "$D/client/run.log" 2>&1) &
	client=$!
	kill_on_exit $client
fi

start=$(date +%s)
server_status=0
wait $server || server_status=$?
sleep 5
if [ -n "${SYNC_CLIENT_DISPLAY:-}" ]; then
	kill -9 $client 2>/dev/null || true
else
	kill $client 2>/dev/null || true
fi
wait $client 2>/dev/null || true
if [ -n "$shooter" ]; then
	kill $shooter 2>/dev/null || true
	wait $shooter 2>/dev/null || true
fi
KILL_ON_EXIT=
KILL_HARD_ON_EXIT=
# A build without peeps_speed, such as an older frozen one, runs the whole test in real time.
pace="in real time"
grep -q 'speed,2000' "$D/server/run.log" && pace="at 20x from the join"
echo "sync: $(( $(date +%s) - start )) s $pace on port $port, server exit $server_status"
grep -m1 "has been disconnected" "$D/server/run.log" | sed "s/^/sync: the server dropped the client: /" || true
drop_binary "$D"

status=0
python3 -I "$TOOLS/test_logs.py" check "$D/server" "$MONTHS" --exit "$server_status" || status=1
python3 -I "$TOOLS/test_logs.py" check "$D/client" "$MONTHS" || status=1
python3 -I "$TOOLS/test_logs.py" compare sync "$D/server" "$D/client" "$MONTHS" || status=1
exit $status
