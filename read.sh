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
SCRIPTS="$(dirname "$(dirname "$OPENOCD")")/share/openocd/scripts"
BOARD_CFG="$ROOT/zephyr/boards/adafruit/feather_stm32f405/support/openocd.cfg"

# Without --reset, attach to the running app (works because DEBUG_SLEEP_STOP keeps debug access alive).
RESET_CFG="reset_config srst_only srst_nogate"
START_CMD="init"
if [[ "${1:-}" == "--reset" ]]; then
	RESET_CFG="reset_config srst_only srst_nogate connect_assert_srst"
	START_CMD="init; reset run"
fi

"$OPENOCD" -s "$SCRIPTS" -f "$BOARD_CFG" \
	-c "$RESET_CFG" \
	-c "$START_CMD" \
	-c 'rtt setup 0x20000000 0x20000 "SEGGER RTT"' \
	-c "rtt start" \
	-c "rtt server start $PORT 0" \
	>/tmp/rtt-openocd.log 2>&1 &
OCD_PID=$!
trap 'kill $OCD_PID 2>/dev/null || true' EXIT INT TERM

# Wait for the RTT server to come up.
for _ in $(seq 1 50); do
	if grep -q "Listening on port $PORT for rtt" /tmp/rtt-openocd.log 2>/dev/null; then break; fi
	if ! kill -0 $OCD_PID 2>/dev/null; then
		echo "OpenOCD exited early:" >&2
		tail -20 /tmp/rtt-openocd.log >&2
		exit 1
	fi
	sleep 0.1
done

echo "--- RTT on localhost:$PORT (Ctrl+C to quit; OpenOCD log: /tmp/rtt-openocd.log) ---"
nc localhost "$PORT"
