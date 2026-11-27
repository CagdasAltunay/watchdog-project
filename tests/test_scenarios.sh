
#!/usr/bin/env bash

set -Eeuo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

WATCHDOG="./watchdog"
LOG_FILE="watchdog.log"

TMP_DIR="$(mktemp -d)"
CONSOLE_LOG="$TMP_DIR/watchdog-console.log"
BACKUP_LOG="$TMP_DIR/original-watchdog.log"

WATCHDOG_PID=""
HAD_OLD_LOG=0

# Preserve an existing log file.
if [[ -f "$LOG_FILE" ]]; then
    cp -p "$LOG_FILE" "$BACKUP_LOG"
    HAD_OLD_LOG=1
fi

cleanup() {
    local status=$?

    trap - EXIT INT TERM

    if [[ -n "$WATCHDOG_PID" ]] &&
       kill -0 "$WATCHDOG_PID" 2>/dev/null; then

        kill -TERM "$WATCHDOG_PID" 2>/dev/null || true

        for _ in {1..20}; do
            kill -0 "$WATCHDOG_PID" 2>/dev/null || break
            sleep 0.1
        done

        if kill -0 "$WATCHDOG_PID" 2>/dev/null; then
            kill -KILL "$WATCHDOG_PID" 2>/dev/null || true
        fi

        wait "$WATCHDOG_PID" 2>/dev/null || true
    fi

    if (( HAD_OLD_LOG )); then
        cp -p "$BACKUP_LOG" "$LOG_FILE"
    else
        rm -f "$LOG_FILE"
    fi

    rm -rf "$TMP_DIR"
    exit "$status"
}

trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

pass() {
    printf '[PASS] %s\n' "$1"
}

fail() {
    printf '[FAIL] %s\n' "$1" >&2
    exit 1
}

wait_for_log() {
    local message="$1"
    local timeout="$2"
    local elapsed=0

    while (( elapsed < timeout * 5 )); do
        if grep -Fq -- "$message" "$LOG_FILE"; then
            return 0
        fi

        if [[ -n "$WATCHDOG_PID" ]] &&
           ! kill -0 "$WATCHDOG_PID" 2>/dev/null; then
            return 1
        fi

        sleep 0.2
        elapsed=$((elapsed + 1))
    done

    return 1
}

get_latest_worker_a_pid() {
    sed -n \
        's/.*START worker-A pid=\([0-9][0-9]*\).*/\1/p' \
        "$LOG_FILE" | tail -n 1
}

wait_for_new_worker_a() {
    local old_pid="$1"
    local new_pid=""
    local elapsed=0

    while (( elapsed < 50 )); do
        new_pid="$(get_latest_worker_a_pid)"

        if [[ -n "$new_pid" && "$new_pid" != "$old_pid" ]]; then
            printf '%s\n' "$new_pid"
            return 0
        fi

        sleep 0.2
        elapsed=$((elapsed + 1))
    done

    return 1
}

start_watchdog() {
    : > "$LOG_FILE"
    : > "$CONSOLE_LOG"

    "$ROOT_DIR/watchdog" > "$CONSOLE_LOG" 2>&1 &
    WATCHDOG_PID=$!

    for worker in A B C; do
        if ! wait_for_log "START worker-${worker} pid=" 10; then
            cat "$CONSOLE_LOG"
            fail "Worker-${worker} did not start"
        fi
    done
}

# Check prerequisites.
if [[ ! -x "$ROOT_DIR/watchdog" ]]; then
    fail "watchdog executable not found. Run make first."
fi

if [[ ! -x "$ROOT_DIR/worker" ]]; then
    fail "worker executable not found. Run make first."
fi

if command -v pgrep >/dev/null 2>&1 &&
   pgrep -x watchdog >/dev/null 2>&1; then
    fail "Another watchdog is running. Stop it before testing."
fi

printf '\nWatchdog automated test scenarios\n'
printf '==================================\n\n'

# --------------------------------------------------
# TEST 1: Normal operation
# --------------------------------------------------

start_watchdog

pass "Normal operation: all three configured workers started"

# --------------------------------------------------
# TEST 5: Status reporting
# --------------------------------------------------

kill -USR1 "$WATCHDOG_PID"

if wait_for_log "PROCESS STATUS REPORT" 5 &&
   grep -Fq "STATUS worker-A PID=" "$LOG_FILE"; then
    pass "SIGUSR1 status reporting"
else
    fail "SIGUSR1 status report was not recorded"
fi

# --------------------------------------------------
# TEST 3: Unexpected termination
# --------------------------------------------------

worker_a_pid="$(get_latest_worker_a_pid)"

if [[ -z "$worker_a_pid" ]]; then
    fail "Could not determine worker-A PID"
fi

kill -KILL "$worker_a_pid"

if ! wait_for_log \
    "CRASH worker-A pid=$worker_a_pid killed by signal 9" 10; then
    fail "Unexpected termination was not detected"
fi

if ! wait_for_log "RESTART worker-A attempt 1/3" 5; then
    fail "Worker-A restart was not recorded"
fi

new_worker_a_pid="$(wait_for_new_worker_a "$worker_a_pid")" ||
    fail "Worker-A was not restarted"

pass "Unexpected termination: worker-A restarted with new PID"

# --------------------------------------------------
# TEST 2: Normal termination
# --------------------------------------------------

if wait_for_log "EXIT worker-C" 15; then
    pass "Normal termination: worker-C exited successfully"
else
    fail "Normal termination was not recorded"
fi

# --------------------------------------------------
# TEST 4: Restart limit
# --------------------------------------------------

if wait_for_log \
    "GIVEUP worker-B restart limit (3) reached" 35; then
    pass "Restart limit: worker-B stopped after three restarts"
else
    fail "Restart limit was not enforced"
fi

# --------------------------------------------------
# TEST 7: Log verification
# --------------------------------------------------

required_events=(
    "START worker-A"
    "EXIT worker-C"
    "CRASH worker-A"
    "RESTART worker-A"
    "GIVEUP worker-B"
    "PROCESS STATUS REPORT"
)

for event in "${required_events[@]}"; do
    if ! grep -Fq "$event" "$LOG_FILE"; then
        fail "Missing log event: $event"
    fi
done

if ! grep -Eq \
    '^\[[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9]{2}:[0-9]{2}:[0-9]{2}\]' \
    "$LOG_FILE"; then
    fail "Log timestamps are missing or invalid"
fi

pass "Log verification: required events and timestamps found"

# --------------------------------------------------
# TEST 6: Graceful shutdown using SIGTERM
# --------------------------------------------------

kill -TERM "$WATCHDOG_PID"

if ! wait_for_log "WATCHDOG shutdown completed (exit_status=0)" 10; then
    fail "SIGTERM shutdown did not complete successfully"
fi

if ! grep -Fq "STOPPED worker-A" "$LOG_FILE"; then
    fail "Worker-A was not recorded as stopped"
fi

wait "$WATCHDOG_PID" || fail "Watchdog exited with an error"
WATCHDOG_PID=""

pass "Graceful shutdown using SIGTERM"

# --------------------------------------------------
# TEST 6: Graceful shutdown using SIGINT
# --------------------------------------------------

start_watchdog

kill -INT "$WATCHDOG_PID"

if ! wait_for_log "WATCHDOG shutdown completed (exit_status=0)" 10; then
    fail "SIGINT shutdown did not complete successfully"
fi

wait "$WATCHDOG_PID" || fail "Watchdog exited with an error"
WATCHDOG_PID=""

pass "Graceful shutdown using SIGINT"

printf '\n==================================\n'
printf 'All automated test scenarios passed.\n'
printf '==================================\n'
