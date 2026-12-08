#!/usr/bin/env bash
# View the app's console/log output over SEGGER RTT through the ST-Link (SWD only, no UART pins).
#
#   ./rtt.sh            attach to the running app (no reset) and stream output
#   ./rtt.sh --reset    reset the board first so you see boot messages from the start
#
# Requires the firmware to be built with CONFIG_USE_SEGGER_RTT=y and
# CONFIG_STM32_ENABLE_DEBUG_SLEEP_STOP=y (see app/prj.conf). Ctrl+C to quit.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PORT="${RTT_PORT:-9090}"

OPENOCD="${OPENOCD:-}"
if [[ -z "$OPENOCD" ]]; then
	OPENOCD="$(ls -d "$HOME"/zephyr-sdk-*/hosttools/sysroots/x86_64-pokysdk-linux/usr/bin/openocd 2>/dev/null | sort -V | tail -1 || true)"
	[[ -n "$OPENOCD" ]] || OPENOCD="$(command -v openocd)"
fi
if [[ -d /opt/homebrew/share/openocd/scripts ]]; then
	SCRIPTS=/opt/homebrew/share/openocd/scripts
else
	SCRIPTS="$(dirname "$(dirname "$OPENOCD")")/share/openocd/scripts"
fi
BOARD_CFG="$ROOT/app/boards/generate/mycsology_main/support/openocd.cfg"

# Drop any leftover listener so a second ./rtt.sh does not hang on connect.
if lsof -nP -iTCP:"$PORT" -sTCP:LISTEN >/dev/null 2>&1; then
	echo "Port $PORT already in use — killing previous RTT/OpenOCD..." >&2
	pkill -f "rtt server start $PORT" 2>/dev/null || true
	pkill -f "nc localhost $PORT" 2>/dev/null || true
	# Prefer board openocd; fall back broadly if needed.
	pkill -f "openocd.*mycsology_main" 2>/dev/null || true
	sleep 0.4
fi

# Without --reset, attach to the running app without pulsing NRST
# (openocd.cfg enables connect_assert_srst, so explicitly turn it off here).
RESET_CFG="reset_config srst_only srst_nogate connect_deassert_srst"
START_CMD="init"
if [[ "${1:-}" == "--reset" ]]; then
	RESET_CFG="reset_config srst_only srst_nogate connect_assert_srst"
	START_CMD="init; reset run; sleep 250"
fi

: >/tmp/rtt-openocd.log
"$OPENOCD" -s "$SCRIPTS" -f "$BOARD_CFG" \
	-c "$RESET_CFG" \
	-c "$START_CMD" \
	-c 'rtt setup 0x20000000 0x20000 "SEGGER RTT"' \
	-c "rtt start" \
	-c "rtt server start $PORT 0" \
	>/tmp/rtt-openocd.log 2>&1 &
OCD_PID=$!
<<<<<<< HEAD
trap 'kill $OCD_PID 2>/dev/null || true' EXIT INT TERM

# Wait for the RTT server to come up.
for _ in $(seq 1 50); do
	if grep -q "Listening on port $PORT for rtt" /tmp/rtt-openocd.log 2>/dev/null; then break; fi
	if ! kill -0 $OCD_PID 2>/dev/null; then
		echo "OpenOCD exited early:" >&2
		tail -20 /tmp/rtt-openocd.log >&2
=======
NC_PID=""
cleanup() {
	[[ -n "$NC_PID" ]] && kill "$NC_PID" 2>/dev/null || true
	kill "$OCD_PID" 2>/dev/null || true
}
trap cleanup EXIT INT TERM

# Wait for the RTT server to come up (or fail fast on SWD/power problems).
for _ in $(seq 1 50); do
	if grep -q "Listening on port $PORT for rtt" /tmp/rtt-openocd.log 2>/dev/null; then
		break
	fi
	if ! kill -0 "$OCD_PID" 2>/dev/null; then
		echo "OpenOCD exited early:" >&2
		tail -25 /tmp/rtt-openocd.log >&2
		exit 1
	fi
	if grep -q "unable to connect to the target\|init mode failed" /tmp/rtt-openocd.log 2>/dev/null; then
		echo "OpenOCD could not attach (check board power / ST-Link Vtarget):" >&2
		tail -25 /tmp/rtt-openocd.log >&2
>>>>>>> jake_integration_branch
		exit 1
	fi
	sleep 0.1
done

<<<<<<< HEAD
echo "--- RTT on localhost:$PORT (Ctrl+C to quit; OpenOCD log: /tmp/rtt-openocd.log) ---"
nc localhost "$PORT"
=======
if ! grep -q "Listening on port $PORT for rtt" /tmp/rtt-openocd.log 2>/dev/null; then
	echo "Timed out waiting for RTT server:" >&2
	tail -25 /tmp/rtt-openocd.log >&2
	exit 1
fi
if grep -q "No control block found" /tmp/rtt-openocd.log 2>/dev/null; then
	echo "Warning: RTT control block not found (try ./rtt.sh --reset)" >&2
fi

echo "--- RTT on localhost:$PORT (Ctrl+C to quit; OpenOCD log: /tmp/rtt-openocd.log) ---"

# Python client: macOS nc often exits on brief OpenOCD RTT drops and leaves the
# terminal looking "hung" or empty. Reconnect while OpenOCD is still alive.
python3 - "$PORT" <<'PY' &
import socket, sys, time
port = int(sys.argv[1])
while True:
    try:
        with socket.create_connection(("127.0.0.1", port), timeout=2.0) as s:
            s.settimeout(1.0)
            while True:
                try:
                    data = s.recv(4096)
                except socket.timeout:
                    continue
                if not data:
                    break
                sys.stdout.buffer.write(data)
                sys.stdout.buffer.flush()
    except OSError:
        time.sleep(0.25)
        continue
PY
NC_PID=$!

while kill -0 "$OCD_PID" 2>/dev/null && kill -0 "$NC_PID" 2>/dev/null; do
	fails=$(grep -c "Examination failed\|unable to connect to the target" /tmp/rtt-openocd.log 2>/dev/null || true)
	if [[ "${fails:-0}" -ge 12 ]]; then
		echo >&2
		echo "SWD/RTT link lost (power cycle or bad Vtarget). Restart ./rtt.sh after board is up." >&2
		exit 1
	fi
	sleep 1
done

if ! kill -0 "$OCD_PID" 2>/dev/null; then
	echo >&2
	echo "OpenOCD exited — SWD dropped. Check board power / ST-Link cable, then rerun." >&2
	tail -15 /tmp/rtt-openocd.log >&2 || true
	exit 1
fi

wait "$NC_PID" 2>/dev/null || true
>>>>>>> jake_integration_branch
