#!/bin/bash
# run_agent_test.sh - integration test of the agent (mods/agent) under Wine
#
# Runs probe.exe with the test DLL (the normal build, aimed at probe.exe) and the agent in wsmod/mods, as the
# launcher sets a client view up: without an account the agent ends the game before its own code runs; with one, it
# takes the account out of the environment and writes it nowhere, reports its stage, and its connection guard refuses
# connections off the allowed networks (with connect and with ConnectEx, which programs get from WSAIoctl) and lets
# loopback ones through. The launcher itself is tested by run_launcher_test.sh.
# Uses the same Wine prefix as run_wine_test.sh (WSMOD_WINEPREFIX, else ~/.cache/wsmod-wine-prefix) and a fresh WORKDIR.
#
# Usage: run_agent_test.sh PROBE_EXE TEST_VERSION_DLL AGENT_DLL WORKDIR
# (Meson passes the built files: meson test -C buildDir --suite wine)
#
# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

set -euo pipefail
[ $# -eq 4 ] || { echo "usage: $0 PROBE_EXE TEST_VERSION_DLL AGENT_DLL WORKDIR" >&2; exit 2; }
PROBE=$(realpath "$1"); TEST_DLL=$(realpath "$2"); AGENT_DLL=$(realpath "$3")
mkdir -p "$4"; DIR=$(realpath "$4")

export WINEPREFIX="${WSMOD_WINEPREFIX:-$HOME/.cache/wsmod-wine-prefix}" WINEDEBUG=-all WINEARCH=win64 DISPLAY=
export WAYLAND_DISPLAY=   # no display at all, so a crash shows no dialog on the desktop (DISPLAY= alone leaves Wayland)
export WINEDLLOVERRIDES="version=n,b"   # load our version.dll, not Wine's own (see run_wine_test.sh)
mkdir -p "$WINEPREFIX"

rm -rf "$DIR"; mkdir -p "$DIR/wsmod/mods"
cp "$PROBE" "$DIR/probe.exe"
cp "$TEST_DLL" "$DIR/version.dll"
cp "$AGENT_DLL" "$DIR/wsmod/mods/"

LOG="$DIR/wsmod.log"
# the account's values hold markers that must never turn up in a file or in the program's output
ACCOUNT="wsmod-test-SECRETACCOUNT@example.com"
PASSWORD='pw#;"SECRETPASSWORD'

fail=0
# Checks that a file contains a fixed string; prints "ok" or "FAIL" with the description, and sets fail on failure.
# $1 = description, $2 = file, $3 = the fixed string
expect() {
    if grep -qF -- "$3" "$2"; then echo "ok   $1"; else echo "FAIL $1 (missing: $3)"; fail=1; fi
}
# Checks that a file does not contain a fixed string; prints "ok" or "FAIL", and sets fail on failure.
# $1 = description, $2 = file, $3 = the fixed string that must be absent
expect_not() {
    if grep -qF -- "$3" "$2"; then echo "FAIL $1 (found: $3)"; fail=1; else echo "ok   $1"; fi
}
# Checks that two values are equal; prints "ok" or "FAIL", and sets fail on failure.
# $1 = description, $2 = the value, $3 = the value wanted
expect_equal() {
    if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got: $2, wanted: $3)"; fail=1; fi
}
# Checks that no file under WORKDIR, and no output, holds either secret marker; prints "ok" or "FAIL".
# $1 = description
expect_no_secrets() {
    if grep -rqE 'SECRETACCOUNT|SECRETPASSWORD' "$DIR"; then
        echo "FAIL $1 (a secret marker is in: $(grep -rlE 'SECRETACCOUNT|SECRETPASSWORD' "$DIR" | tr '\n' ' '))"; fail=1
    else echo "ok   $1"; fi
}
# Runs probe.exe in WORKDIR after deleting wsmod.log, saving its output and its exit code.
# $1 = name of the stdout file (in WORKDIR); the environment says the rest (the account, PROBE_CONNECT, ...)
run_probe() {
    rm -f "$LOG"
    set +e
    # pipefail (set above) makes the pipeline's status probe.exe's when it fails
    (cd "$DIR" && wine probe.exe | tr -d '\r' > "$1")
    EXIT_CODE=$?
    set -e
}

# --- no account: the agent ends the game before the game's own code runs ------------------------------------------
run_probe out_no_account.txt
expect_equal "no account: the game is ended (exit code 70)" "$EXIT_CODE" "70"
expect_not "no account: the game's own code never ran" "$DIR/out_no_account.txt" "main_ran"
expect "log: the agent says where the game may connect" "$LOG" "agent: version 1; the game may connect only to 127.0.0.0/8,::1/128"
expect "log: no account refused"                        "$LOG" "agent: stage refused: no account from the launcher (WSMOD_TEST_ACCOUNT and WSMOD_TEST_PASSWORD)"
WSMOD_TEST_ACCOUNT="$ACCOUNT" run_probe out_no_password.txt
expect_equal "no password: the game is ended (exit code 70)" "$EXIT_CODE" "70"
expect_no_secrets "no password: the account is in no file and no output"

# --- a run: the account taken out of the environment, the stage reported ------------------------------------------
WSMOD_TEST_ACCOUNT="$ACCOUNT" WSMOD_TEST_PASSWORD="$PASSWORD" WSMOD_TEST_CHARACTER="Testy" run_probe out_run.txt
expect_equal "run: the game runs (exit code 0)"         "$EXIT_CODE" "0"
expect "run: the account is gone from the environment"  "$DIR/out_run.txt" "account_env=absent"
expect "log: the guard is installed"                    "$LOG" "agent: guard: connections go only to the allowed networks"
expect "log: the character"                             "$LOG" "agent: realm (none named), character Testy"
expect "log: the stage"                                 "$LOG" "agent: stage game_starting: the login stage is not built yet"
expect_no_secrets "run: the account is in no file and no output"

# --- the connection guard: off the allowed networks refused, loopback let through, with connect and ConnectEx -----
PORT=$(python3 -I -c 'import socket; s = socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1])')
python3 -I -m http.server "$PORT" --bind 127.0.0.1 > /dev/null 2>&1 &
LISTENER=$!
trap 'kill $LISTENER 2>/dev/null || true' EXIT
until python3 -I -c "import socket, sys; s = socket.socket(); sys.exit(s.connect_ex(('127.0.0.1', $PORT)))"; do sleep 0.2; done
PROBE_CONNECT=192.0.2.1:80 PROBE_CONNECT_EX=192.0.2.1:81 WSMOD_TEST_ACCOUNT="$ACCOUNT" WSMOD_TEST_PASSWORD="$PASSWORD" \
    run_probe out_guard_far.txt
expect "guard: connect off the networks refused (WSAENETUNREACH)"   "$DIR/out_guard_far.txt" "connect=error 10051"
expect "guard: ConnectEx off the networks refused (WSAENETUNREACH)" "$DIR/out_guard_far.txt" "connect_ex=error 10051"
expect "log: the refused connect"                       "$LOG" "agent: guard: refused a connection to 192.0.2.1 port 80 (connect; not on an allowed network)"
expect "log: the refused ConnectEx"                     "$LOG" "agent: guard: refused a connection to 192.0.2.1 port 81 (ConnectEx; not on an allowed network)"
PROBE_CONNECT=127.0.0.1:$PORT PROBE_CONNECT_EX=127.0.0.1:$PORT WSMOD_TEST_ACCOUNT="$ACCOUNT" WSMOD_TEST_PASSWORD="$PASSWORD" \
    run_probe out_guard_near.txt
expect "guard: connect to loopback let through"         "$DIR/out_guard_near.txt" "connect=ok"
expect "guard: ConnectEx to loopback let through"       "$DIR/out_guard_near.txt" "connect_ex=ok"
expect_not "log: nothing refused"                       "$LOG" "agent: guard: refused"

if [ $fail -eq 0 ]; then echo "test agent: all checks passed"; else echo "test agent: FAILED"; fi
exit $fail
