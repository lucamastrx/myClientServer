#!/usr/bin/env bash
#
# Integration tests: run the real server and the real client on localhost.
#
# Usage: tests/integration_tests.sh [BIN_DIR]     (default: bin)
#
# Exits with status 0 if every test passes, 1 otherwise. Logs of a failed run
# are kept in a temporary directory whose path is printed at the end.

set -u

BIN_DIR=$(cd "${1:-bin}" && pwd)
CLIENT="$BIN_DIR/client"
SERVER="$BIN_DIR/server"
TESTS_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
DATA_DIR="$TESTS_DIR/data"
FAKE_PEER="$TESTS_DIR/fake_peer.py"

WORK_DIR=$(mktemp -d "${TMPDIR:-/tmp}/mcs-tests.XXXXXX")
IN_DIR="$WORK_DIR/in"
OUT_DIR="$WORK_DIR/out"
LOG_DIR="$WORK_DIR/logs"
mkdir -p "$IN_DIR" "$OUT_DIR" "$LOG_DIR"

export NO_COLOR=1
unset MCS_INPUT_FILE MCS_KEY MCS_THREADS MCS_SERVER_ADDR MCS_PORT MCS_PREFIX MCS_MAX_CONN

PASSED=0
FAILED=0
SKIPPED=0
SERVER_PID=""
PORT=""

# --------------------------------------------------------------------------
# Helpers
# --------------------------------------------------------------------------

section() { printf '\n%s\n' "$1"; }
pass() { PASSED=$((PASSED + 1)); printf '  [PASS] %s\n' "$1"; }
skip() { SKIPPED=$((SKIPPED + 1)); printf '  [SKIP] %s\n' "$1"; }
fail() {
    FAILED=$((FAILED + 1))
    printf '  [FAIL] %s\n' "$1"
    if [ -n "${2:-}" ] && [ -f "$2" ]; then
        tail -n 15 "$2" | sed 's/^/         | /'
    fi
}

stop_server() {
    if [ -n "$SERVER_PID" ]; then
        kill "$SERVER_PID" 2>/dev/null
        wait "$SERVER_PID" 2>/dev/null
        SERVER_PID=""
    fi
}

cleanup() {
    stop_server
    local pid
    for pid in $(jobs -p); do
        kill "$pid" 2>/dev/null
    done
    if [ "$FAILED" -eq 0 ]; then
        rm -rf "$WORK_DIR"
    else
        printf '\nLogs and files kept in %s\n' "$WORK_DIR"
    fi
}
trap cleanup EXIT

random_port() { echo $((20000 + RANDOM % 40000)); }

# wait_for_line FILE TEXT [TIMEOUT_TENTHS]: waits until FILE contains TEXT.
wait_for_line() {
    local tries=${3:-50}
    for ((i = 0; i < tries; i++)); do
        grep -qF -- "$2" "$1" 2>/dev/null && return 0
        sleep 0.1
    done
    return 1
}

# start_server THREADS MAX_CONNECTIONS: starts the server on a free port.
start_server() {
    stop_server
    : > "$LOG_DIR/server.log"
    for _ in 1 2 3 4 5 6 7 8 9 10; do
        PORT=$(random_port)
        "$SERVER" -p "$1" -l "$2" -s "$OUT_DIR/recv" -t "$PORT" >> "$LOG_DIR/server.log" 2>&1 &
        SERVER_PID=$!
        if wait_for_line "$LOG_DIR/server.log" "listening on port $PORT"; then
            return 0
        fi
        stop_server
    done
    echo "cannot start the server:"
    cat "$LOG_DIR/server.log"
    exit 1
}

# send FILE [THREADS] [KEY]: runs the client against the test server.
send() {
    "$CLIENT" -f "$1" -p "${2:-4}" -k "${3:-emiliano}" -a 127.0.0.1 -t "$PORT" \
        > "$LOG_DIR/client.log" 2>&1
}

# wait_output NAME: waits until the server has saved NAME, prints the path.
# (The server sends the acknowledgement before writing the file, as required
# by the assignment, so the client may exit before the file exists.)
wait_output() {
    local line
    wait_for_line "$LOG_DIR/server.log" "_$1' (" 100 || return 1
    line=$(grep -F -- "_$1' (" "$LOG_DIR/server.log" | tail -n 1)
    line=${line#*saved \'}
    printf '%s\n' "${line%\' (*}"
}

# make_random NAME SIZE: creates a file with random content, prints its path.
make_random() {
    head -c "$2" /dev/urandom > "$IN_DIR/$1"
    printf '%s\n' "$IN_DIR/$1"
}

# check_roundtrip DESCRIPTION FILE [THREADS] [KEY]
check_roundtrip() {
    local description=$1 file=$2 name output
    name=$(basename "$file")
    if ! send "$file" "${3:-4}" "${4:-emiliano}"; then
        fail "$description: client failed" "$LOG_DIR/client.log"
        return
    fi
    if ! output=$(wait_output "$name"); then
        fail "$description: output file not saved" "$LOG_DIR/server.log"
        return
    fi
    if cmp -s "$file" "$output"; then
        pass "$description"
    else
        fail "$description: decrypted file differs from the original"
    fi
}

# expect_failure DESCRIPTION COMMAND...: the command must exit with status 1.
expect_failure() {
    local description=$1 status
    shift
    timeout 10 "$@" > "$LOG_DIR/cmd.log" 2>&1
    status=$?
    if [ "$status" -eq 1 ] && grep -q "error" "$LOG_DIR/cmd.log"; then
        pass "$description"
    else
        fail "$description (exit status $status)" "$LOG_DIR/cmd.log"
    fi
}

have_python() { command -v python3 > /dev/null 2>&1; }

# --------------------------------------------------------------------------
# Tests
# --------------------------------------------------------------------------

test_round_trips() {
    section "Round trips (client -> server -> file)"
    start_server 4 4

    cp "$DATA_DIR/hello.txt" "$IN_DIR/hello.txt"
    cp "$DATA_DIR/sonnet.txt" "$IN_DIR/sonnet.txt"
    cp "$DATA_DIR/empty.txt" "$IN_DIR/empty.txt"
    cp "$DATA_DIR/hello.txt" "$IN_DIR/my notes.txt"

    check_roundtrip "short text file (12 bytes, 1 thread)" "$IN_DIR/hello.txt" 1
    check_roundtrip "text file (5179 bytes, 4 threads)" "$IN_DIR/sonnet.txt" 4
    check_roundtrip "empty file" "$IN_DIR/empty.txt" 4
    check_roundtrip "file name with spaces" "$IN_DIR/my notes.txt" 2
    check_roundtrip "1 byte" "$(make_random one.bin 1)" 3
    check_roundtrip "7 bytes (padding)" "$(make_random seven.bin 7)" 3
    check_roundtrip "8 bytes (exactly one block)" "$(make_random eight.bin 8)" 3
    check_roundtrip "9 bytes (block + 1)" "$(make_random nine.bin 9)" 3
    check_roundtrip "1 MiB binary, 64 threads" "$(make_random onemib.bin 1048576)" 64
    check_roundtrip "20 MiB binary (many TCP segments)" "$(make_random big.bin 20000000)" 4

    cp "$DATA_DIR/sonnet.txt" "$IN_DIR/key-numeric.txt"
    check_roundtrip "numeric 64-bit key" "$IN_DIR/key-numeric.txt" 2 18446744073709551615
    cp "$DATA_DIR/sonnet.txt" "$IN_DIR/key-short.txt"
    check_roundtrip "1-character key" "$IN_DIR/key-short.txt" 2 x
    cp "$DATA_DIR/sonnet.txt" "$IN_DIR/key-zero.txt"
    check_roundtrip "key 0 (no-op cipher, warning)" "$IN_DIR/key-zero.txt" 2 0
}

test_configuration() {
    section "Configuration"
    start_server 2 2

    cp "$DATA_DIR/hello.txt" "$IN_DIR/env.txt"
    if MCS_INPUT_FILE="$IN_DIR/env.txt" MCS_KEY=secret MCS_THREADS=2 \
        MCS_SERVER_ADDR=127.0.0.1 MCS_PORT="$PORT" "$CLIENT" > "$LOG_DIR/client.log" 2>&1 &&
        output=$(wait_output env.txt) && cmp -s "$IN_DIR/env.txt" "$output"; then
        pass "client configured only with environment variables"
    else
        fail "client configured only with environment variables" "$LOG_DIR/client.log"
    fi

    cp "$DATA_DIR/hello.txt" "$IN_DIR/override.txt"
    if MCS_PORT=1 MCS_THREADS=999999 "$CLIENT" -f "$IN_DIR/override.txt" -k secret -p 2 \
        -a 127.0.0.1 -t "$PORT" > "$LOG_DIR/client.log" 2>&1; then
        pass "command-line options override environment variables"
    else
        fail "command-line options override environment variables" "$LOG_DIR/client.log"
    fi

    cp "$DATA_DIR/hello.txt" "$IN_DIR/hostname.txt"
    if "$CLIENT" -f "$IN_DIR/hostname.txt" -k secret -p 2 -a localhost -t "$PORT" \
        > "$LOG_DIR/client.log" 2>&1; then
        pass "server address given as a host name (localhost)"
    else
        fail "server address given as a host name (localhost)" "$LOG_DIR/client.log"
    fi

    local env_port env_pid
    env_port=$(random_port)
    MCS_THREADS=2 MCS_PREFIX="$OUT_DIR/env" MCS_MAX_CONN=1 MCS_PORT="$env_port" \
        "$SERVER" > "$LOG_DIR/server-env.log" 2>&1 &
    env_pid=$!
    if wait_for_line "$LOG_DIR/server-env.log" "listening on port $env_port"; then
        pass "server configured only with environment variables"
    else
        fail "server configured only with environment variables" "$LOG_DIR/server-env.log"
    fi
    kill "$env_pid" 2>/dev/null
    wait "$env_pid" 2>/dev/null

    if "$CLIENT" --help > /dev/null && "$SERVER" --help > /dev/null; then
        pass "--help exits successfully"
    else
        fail "--help exits successfully"
    fi
}

test_concurrency() {
    section "Concurrency"
    start_server 2 2

    local pids=() i ok=1
    for i in $(seq 1 10); do
        make_random "parallel-$i.bin" 262144 > /dev/null
        "$CLIENT" -f "$IN_DIR/parallel-$i.bin" -k "key$i" -p 3 -a 127.0.0.1 -t "$PORT" \
            > "$LOG_DIR/parallel-$i.log" 2>&1 &
        pids+=($!)
    done
    for i in "${!pids[@]}"; do
        wait "${pids[$i]}" || ok=0
    done
    for i in $(seq 1 10); do
        output=$(wait_output "parallel-$i.bin") && cmp -s "$IN_DIR/parallel-$i.bin" "$output" || ok=0
    done
    if [ "$ok" -eq 1 ]; then
        pass "10 simultaneous clients with a limit of 2 connections"
    else
        fail "10 simultaneous clients with a limit of 2 connections" "$LOG_DIR/server.log"
    fi

    # Connection limit: occupy the only slot with an idle connection; a second
    # client must wait until that connection is closed.
    start_server 1 1
    exec 3<> "/dev/tcp/127.0.0.1/$PORT"
    wait_for_line "$LOG_DIR/server.log" "handled by process" > /dev/null
    cp "$DATA_DIR/hello.txt" "$IN_DIR/waiting.txt"
    # 3>&- : the client must not inherit (and keep open) the idle connection.
    "$CLIENT" -f "$IN_DIR/waiting.txt" -k secret -p 1 -a 127.0.0.1 -t "$PORT" \
        > "$LOG_DIR/client.log" 2>&1 3>&- &
    local waiting_pid=$!
    sleep 1.5
    if kill -0 "$waiting_pid" 2>/dev/null; then
        pass "with -l 1, a second client waits while the slot is busy"
    else
        fail "with -l 1, a second client waits while the slot is busy" "$LOG_DIR/client.log"
    fi
    exec 3>&-
    if wait "$waiting_pid" && output=$(wait_output waiting.txt) &&
        cmp -s "$IN_DIR/waiting.txt" "$output"; then
        pass "the waiting client is served once the slot is released"
    else
        fail "the waiting client is served once the slot is released" "$LOG_DIR/client.log"
    fi
}

test_robustness() {
    section "Robustness"
    start_server 2 4

    if ! have_python; then
        skip "malformed requests (python3 not available)"
    else
        local reply
        reply=$(python3 "$FAKE_PEER" client "$PORT" bad-name-length)
        if [ "$reply" = "400" ]; then
            pass "empty file name is rejected (400)"
        else
            fail "empty file name is rejected (got '$reply')" "$LOG_DIR/server.log"
        fi

        reply=$(python3 "$FAKE_PEER" client "$PORT" path-traversal)
        if [ "$reply" = "400" ] && [ -z "$(find "$WORK_DIR" -name 'escape.txt*')" ]; then
            pass "path traversal in the file name is rejected (400)"
        else
            fail "path traversal in the file name is rejected (got '$reply')" "$LOG_DIR/server.log"
        fi

        reply=$(python3 "$FAKE_PEER" client "$PORT" too-large)
        if [ "$reply" = "400" ]; then
            pass "oversized length in the header is rejected (400)"
        else
            fail "oversized length in the header is rejected (got '$reply')" "$LOG_DIR/server.log"
        fi

        reply=$(python3 "$FAKE_PEER" client "$PORT" truncated)
        if [ "$reply" = "EOF" ] &&
            wait_for_line "$LOG_DIR/server.log" "before sending the complete ciphertext" &&
            [ -z "$(find "$OUT_DIR" -name '*_file.txt')" ]; then
            pass "truncated upload is detected and nothing is saved"
        else
            fail "truncated upload is detected and nothing is saved (got '$reply')" \
                "$LOG_DIR/server.log"
        fi
    fi

    cp "$DATA_DIR/sonnet.txt" "$IN_DIR/still-alive.txt"
    check_roundtrip "server keeps working after bad requests" "$IN_DIR/still-alive.txt"

    # Existing output file: the server must add " (1)" instead of overwriting.
    # Output names contain the PID of the child process, so pre-create the
    # names for the next PIDs; skip if the PID falls outside the range.
    local next_pid
    next_pid=$(sh -c 'echo $$')
    for ((i = next_pid; i < next_pid + 300; i++)); do
        echo old > "$OUT_DIR/recv_${i}_dup.txt"
    done
    cp "$DATA_DIR/sonnet.txt" "$IN_DIR/dup.txt"
    if send "$IN_DIR/dup.txt" && output=$(wait_output "dup (1).txt"); then
        if cmp -s "$IN_DIR/dup.txt" "$output" &&
            [ "$(cat "${output% (1).txt}.txt")" = "old" ]; then
            pass "existing output file is not overwritten (saved as 'name (1).txt')"
        else
            fail "existing output file is not overwritten" "$LOG_DIR/server.log"
        fi
    else
        skip "existing output file is not overwritten (PID not predictable here)"
    fi

    if have_python; then
        python3 "$FAKE_PEER" server-close "$WORK_DIR/fake.port" &
        local fake_pid=$! status
        wait_for_line "$WORK_DIR/fake.port" "" 50
        sleep 0.2
        "$CLIENT" -f "$IN_DIR/big.bin" -k secret -p 2 -a 127.0.0.1 -t "$(cat "$WORK_DIR/fake.port")" \
            > "$LOG_DIR/client.log" 2>&1
        status=$?
        wait "$fake_pid"
        if [ "$status" -eq 1 ] && grep -q "error" "$LOG_DIR/client.log"; then
            pass "client reports a connection closed by the server (no SIGPIPE crash)"
        else
            fail "client reports a connection closed by the server (exit status $status)" \
                "$LOG_DIR/client.log"
        fi
    else
        skip "connection closed by the server (python3 not available)"
    fi

    local closed_port
    closed_port=$(random_port)
    expect_failure "client reports that no server is listening" \
        "$CLIENT" -f "$IN_DIR/hello.txt" -k secret -p 1 -a 127.0.0.1 -t "$closed_port"
}

test_signals() {
    section "Signals"
    if ! have_python; then
        skip "client is not interrupted while sending (python3 not available)"
        return
    fi

    # A slow fake server makes the client block while sending a large file.
    # SIGTERM arrives during the transfer: it must stay pending until the
    # whole message has been sent.
    local size=67108864 fake_pid client_pid status
    make_random signal.bin "$size" > /dev/null
    rm -f "$WORK_DIR/slow.port" "$WORK_DIR/slow.result"
    python3 "$FAKE_PEER" server-slow "$WORK_DIR/slow.port" 2 "$WORK_DIR/slow.result" &
    fake_pid=$!
    wait_for_line "$WORK_DIR/slow.port" "" 50
    sleep 0.2
    "$CLIENT" -f "$IN_DIR/signal.bin" -k secret -p 4 -a 127.0.0.1 \
        -t "$(cat "$WORK_DIR/slow.port")" > "$LOG_DIR/client.log" 2>&1 &
    client_pid=$!
    sleep 0.8
    kill -TERM "$client_pid" 2>/dev/null
    wait "$client_pid"
    status=$?
    wait "$fake_pid"
    if [ "$(cat "$WORK_DIR/slow.result" 2>/dev/null)" = "$size $size" ] &&
        grep -q "sent 'signal.bin'" "$LOG_DIR/client.log"; then
        pass "SIGTERM during sending is deferred until the data is sent (exit $status)"
    else
        fail "SIGTERM during sending is deferred until the data is sent (exit $status)" \
            "$LOG_DIR/client.log"
    fi
}

test_invalid_arguments() {
    section "Invalid arguments"
    local f="$IN_DIR/hello.txt" a=(-a 127.0.0.1 -t 9)

    expect_failure "client: no arguments" "$CLIENT"
    expect_failure "client: threads = 0" "$CLIENT" -f "$f" -k k -p 0 "${a[@]}"
    expect_failure "client: threads = '3abc'" "$CLIENT" -f "$f" -k k -p 3abc "${a[@]}"
    expect_failure "client: threads = -1" "$CLIENT" -f "$f" -k k -p -1 "${a[@]}"
    expect_failure "client: threads above the limit" "$CLIENT" -f "$f" -k k -p 5000 "${a[@]}"
    expect_failure "client: port = 0" "$CLIENT" -f "$f" -k k -p 1 -a 127.0.0.1 -t 0
    expect_failure "client: port = 70000" "$CLIENT" -f "$f" -k k -p 1 -a 127.0.0.1 -t 70000
    expect_failure "client: empty key" "$CLIENT" -f "$f" -k "" -p 1 "${a[@]}"
    expect_failure "client: text key longer than 8 characters" \
        "$CLIENT" -f "$f" -k toolongkey -p 1 "${a[@]}"
    expect_failure "client: numeric key larger than 64 bits" \
        "$CLIENT" -f "$f" -k 18446744073709551616 -p 1 "${a[@]}"
    expect_failure "client: input file does not exist" \
        "$CLIENT" -f "$IN_DIR/missing.txt" -k k -p 1 "${a[@]}"
    expect_failure "client: input file is a directory" "$CLIENT" -f "$IN_DIR" -k k -p 1 "${a[@]}"
    expect_failure "client: unexpected extra argument" "$CLIENT" -f "$f" -k k -p 1 "${a[@]}" extra

    local p
    p=$(random_port)
    expect_failure "server: no arguments" "$SERVER"
    expect_failure "server: max connections = 0" "$SERVER" -p 1 -s out -l 0 -t "$p"
    expect_failure "server: threads = 0" "$SERVER" -p 0 -s out -l 1 -t "$p"
    expect_failure "server: port = 70000" "$SERVER" -p 1 -s out -l 1 -t 70000
    expect_failure "server: output directory does not exist" \
        "$SERVER" -p 1 -s "$WORK_DIR/missing/out" -l 1 -t "$p"
    expect_failure "server: prefix ending with '/'" "$SERVER" -p 1 -s "$OUT_DIR/" -l 1 -t "$p"

    start_server 1 1
    expect_failure "server: port already in use" \
        "$SERVER" -p 1 -s "$OUT_DIR/second" -l 1 -t "$PORT"
}

# --------------------------------------------------------------------------

for binary in "$CLIENT" "$SERVER"; do
    if [ ! -x "$binary" ]; then
        echo "missing $binary: run 'make' first"
        exit 1
    fi
done

echo "Integration tests (work directory: $WORK_DIR)"
test_round_trips
test_configuration
test_concurrency
test_robustness
test_signals
test_invalid_arguments
stop_server

printf '\n%d passed, %d failed, %d skipped\n' "$PASSED" "$FAILED" "$SKIPPED"
[ "$FAILED" -eq 0 ]
