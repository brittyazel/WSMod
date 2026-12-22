#!/bin/bash
# run_launcher_test.sh - integration test of mods/agent/test_launcher.py under Wine
#
# Runs the launcher on a stand-in install laid out as the real one (WildStar/ with Patch/ and Errors/ next to
# Client64/; Client64/ with probe.exe, a data file, a release version.dll, a DXVK log, and a player's
# wsmod/settings.ini and mod) with the test DLL (WSMod's normal build, aimed at probe.exe) and the agent, a
# stand-in server (a Python HTTP server on a free port) and an account command that keeps the password where the run
# cannot see it. Checks that the game runs from the client view (its log and the run's own settings land there, the
# agent is loaded and the player's mod is not, the performance and graphics features are off), in a fresh copy of the
# tests' Wine prefix and never in the player's, that the client's own folder is left as it was, that the view's links
# and the prefix copy are gone afterwards, that the server is stopped, that the run's login servers and account
# reached the game, that a connection off the allowed networks is refused and reported, and that the password is in
# none of the run's files. Then that the time limit ends a game that runs too long (kept, with --keep, to check the
# view's layout: the install's folders linked, Errors/ and the logs its own), and that a file that is not the agent,
# and the player's own prefix, are refused. The launcher's verdict is "not passed, at game_starting": no stage
# after that is built yet.
# The tests' prefix is run_wine_test.sh's (WSMOD_WINEPREFIX, else ~/.cache/wsmod-wine-prefix); WORKDIR is made fresh.
#
# Usage: run_launcher_test.sh PROBE_EXE TEST_VERSION_DLL AGENT_DLL LAUNCHER_PY WORKDIR
# (Meson passes the built files: meson test -C buildDir --suite wine)
#
# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

set -euo pipefail
[ $# -eq 5 ] || { echo "usage: $0 PROBE_EXE TEST_VERSION_DLL AGENT_DLL LAUNCHER_PY WORKDIR" >&2; exit 2; }
PROBE=$(realpath "$1"); TEST_DLL=$(realpath "$2"); AGENT_DLL=$(realpath "$3"); LAUNCHER=$(realpath "$4")
mkdir -p "$5"; DIR=$(realpath "$5")

TEST_PREFIX="${WSMOD_WINEPREFIX:-$HOME/.cache/wsmod-wine-prefix}"
export WINEDEBUG=-all WINEARCH=win64 DISPLAY=
export WAYLAND_DISPLAY=   # no display at all, so a crash shows no dialog on the desktop (DISPLAY= alone leaves Wayland)
unset WINEDLLOVERRIDES   # the launcher must have the game load WSMod's version.dll, not Wine's own, by itself
rm -rf "$DIR"
# the player's prefix, as far as the launcher can tell: the run must neither use nor make it
export WINEPREFIX="$DIR/players_prefix"
INSTALL="$DIR/install/WildStar"; CLIENT="$INSTALL/Client64"; RUNS="$DIR/runs"; SECRETS="$DIR/server_side"
mkdir -p "$INSTALL/Patch" "$INSTALL/Errors" "$CLIENT/wsmod/mods" "$SECRETS" "$DIR/dxvk"
# a stand-in DXVK: any two 64-bit DLLs do, as in run_wine_test.sh
cp "$AGENT_DLL" "$DIR/dxvk/d3d11.dll"; cp "$AGENT_DLL" "$DIR/dxvk/dxgi.dll"
cp "$PROBE" "$CLIENT/probe.exe"
echo "release build" > "$CLIENT/version.dll"
echo "the player's DXVK log" > "$CLIENT/WildStar64_d3d11.log"
echo "# the player's own settings" > "$CLIENT/wsmod/settings.ini"
echo "not a mod" > "$CLIENT/wsmod/mods/players_mod.dll"
echo "data" > "$CLIENT/bink2w64.dll"
echo "patch" > "$INSTALL/Patch/ClientData.index"
INSTALL_BEFORE=$(cd "$INSTALL" && find . -printf '%p %s %T@\n' | sort)

# a free port for the stand-in server
PORT=$(python3 -I -c 'import socket; s = socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1])')
# the stand-in server: an HTTP server on that port, started as bezgelor_podman.sh starts Bezgelor's (in the
# background, returning once it is ready) and stopped by its process id. Like a server behind rootless podman's port
# forwarding, it takes connections before it is ready (2 s later, when it writes stand_in_server.ready), and the
# account command refuses before then: a launcher that trusted the port alone would fail the run
cat > "$DIR/stand_in_server.sh" <<SCRIPT
#!/bin/bash
# stand_in_server.sh start|stop - the launcher test's server: Python's HTTP server on port $PORT
case "\$1" in
    start)
        python3 -I -m http.server $PORT --bind 127.0.0.1 > /dev/null 2>&1 &
        echo \$! > "$DIR/stand_in_server.pid"
        until python3 -I -c "import socket, sys; s = socket.socket(); sys.exit(s.connect_ex(('127.0.0.1', $PORT)))"; do
            sleep 0.2
        done
        sleep 2
        touch "$DIR/stand_in_server.ready" ;;
    stop) kill "\$(cat "$DIR/stand_in_server.pid")"; rm -f "$DIR/stand_in_server.ready" ;;
esac
SCRIPT
chmod +x "$DIR/stand_in_server.sh"

# Writes a launcher settings file.
# $1 = the file, $2 = the agent DLL, $3 = the tests' Wine prefix, $4 = the time limit in seconds
write_config() {
    cat > "$1" <<EOF
[client]
folder = $CLIENT
exe = probe.exe
launch = wine
wine_prefix = $3
wsmod_dll = $TEST_DLL
dxvk = $DIR/dxvk
agent = $2
[server]
start = $DIR/stand_in_server.sh start
stop = $DIR/stand_in_server.sh stop
create_account = sh -c 'test -f "\$3" && printf %s "\$1" > "\$2"' sh {password} $SECRETS/password $DIR/stand_in_server.ready
host = 127.0.0.1
ports = $PORT
ready_seconds = 30
[run]
output_dir = $RUNS
time_limit_seconds = $4
character = Testy
EOF
}

fail=0
# Checks that a file contains a fixed string; prints "ok" or "FAIL" with the description, and sets fail on failure.
# $1 = description, $2 = file, $3 = the fixed string
expect() {
    if grep -qF -- "$3" "$2"; then echo "ok   $1"; else echo "FAIL $1 (missing: $3)"; fail=1; fi
}
# Checks that two values are equal; prints "ok" or "FAIL", and sets fail on failure.
# $1 = description, $2 = the value, $3 = the value wanted
expect_equal() {
    if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got: $2, wanted: $3)"; fail=1; fi
}
# Checks a condition given as a command; prints "ok" or "FAIL", and sets fail on failure.
# $1 = description, the rest = the command
expect_true() {
    local description="$1"; shift
    if "$@"; then echo "ok   $description"; else echo "FAIL $description"; fail=1; fi
}
# Runs the launcher with a settings file, saving its output and its exit code.
# $1 = the settings file, $2 = the output file, the rest = more arguments for the launcher; the environment says the
# rest (PROBE_CONNECT, PROBE_SLEEP_MS)
run_launcher() {
    local config="$1" out="$2"; shift 2
    set +e
    python3 -I "$LAUNCHER" --config "$config" "$@" > "$out" 2>&1
    LAUNCHER_EXIT=$?
    set -e
    sed 's/^/    | /' "$out"
}

# --- a run -------------------------------------------------------------------------------------------------------
write_config "$DIR/launcher.ini" "$AGENT_DLL" "$TEST_PREFIX" 60
# the probe tries a connection off the allowed networks, as the game would to a live host
PROBE_CONNECT=192.0.2.1:80 run_launcher "$DIR/launcher.ini" "$DIR/launcher_out.txt"
RUN=$(find "$RUNS" -mindepth 1 -maxdepth 1 -type d | head -1)
VIEW="$RUN/client/Client64"

expect_equal "launcher: not passed (exit code 1)"       "$LAUNCHER_EXIT" "1"
expect "launcher: the run got as far as it can yet"     "$DIR/launcher_out.txt" "NOT PASSED: the game ended at stage game_starting (the login stage is not built yet)"
expect "launcher: waited for the server's port"        "$DIR/launcher_out.txt" "server: ports $PORT on 127.0.0.1 take connections"
expect "launcher: stopped the server"                  "$DIR/launcher_out.txt" "server: stopped"
expect_true "the server's port is closed afterwards"   python3 -I -c "import socket, sys; s = socket.socket(); sys.exit(s.connect_ex(('127.0.0.1', $PORT)) == 0)"
expect_true "the run's folder has summary.json"        test -f "$RUN/summary.json"
expect_true "the view has WSMod's version.dll"         cmp -s "$VIEW/version.dll" "$TEST_DLL"
expect_true "the view has the agent in Client64/wsmod/mods/agent.dll" cmp -s "$VIEW/wsmod/mods/agent.dll" "$AGENT_DLL"
expect_true "the view has DXVK in wsmod/mods"          cmp -s "$VIEW/wsmod/mods/d3d11.dll" "$DIR/dxvk/d3d11.dll"
# probe.exe is not WildStar, so dxvk_load takes the pair and then stops, as in run_wine_test.sh
expect "log: WSMod took DXVK's pair from wsmod/mods"   "$VIEW/wsmod.log" "dxvk_load: the game's DirectX loading is not the build this knows"
expect_true "log: neither of the pair was missing"      sh -c "! grep -q 'dxvk_load: only' '$VIEW/wsmod.log'"
expect_true "the view has an Errors/ of its own"       test -d "$RUN/client/Errors" -a ! -L "$RUN/client/Errors"
expect_true "the view has not the player's mod"        test ! -e "$VIEW/wsmod/mods/players_mod.dll"
expect_true "the view has the run's wsmod.log"         test -f "$VIEW/wsmod.log"
expect "log: the agent ran in the view"                "$VIEW/wsmod.log" "agent: version 1; the game may connect only to 127.0.0.0/8,::1/128"
expect "log: the agent got the character"              "$VIEW/wsmod.log" "agent: realm (none named), character Testy"
expect_true "settings.ini is the run's, with WSMod's version" grep -qE '^# WSMod [^ ]+ settings' "$VIEW/wsmod/settings.ini"
expect "settings.ini: the patcher is the local server"  "$VIEW/wsmod/settings.ini" "patcher = 127.0.0.1"
expect "log: the run's settings.ini was taken as it is" "$VIEW/wsmod.log" "feature: url_mapper disabled by settings.ini"
expect "log: performance features are off"             "$VIEW/wsmod.log" "feature: parallel_draws disabled by settings.ini"
expect "log: graphics features are off"                "$VIEW/wsmod.log" "feature: ssao disabled by settings.ini"
expect_true "log: the run's settings.ini was not replaced" sh -c "! grep -q 'settings: wsmod.settings.ini was from' '$VIEW/wsmod.log'"
expect_true "the player's settings were not read"      sh -c "! grep -q 'player' '$VIEW/wsmod/settings.ini'"
expect "summary: the features that ran"                "$RUN/summary.json" '"custom_server"'
expect_true "summary: no performance or graphics feature ran" sh -c "! grep -qE '\"(parallel_draws|ssao|shadows)\"' '$RUN/summary.json'"
expect "launcher: a fresh copy of the tests' prefix"   "$DIR/launcher_out.txt" "prefix: a fresh copy of $TEST_PREFIX"
expect_true "the prefix copy is gone afterwards"       test ! -e "$RUN/wineprefix"
expect_true "the player's prefix was never made"       test ! -e "$DIR/players_prefix"
expect_equal "no links are left in the view"           "$(find "$RUN/client" -type l | wc -l)" "0"
expect_equal "the client's own folder is as it was"    "$(cd "$INSTALL" && find . -printf '%p %s %T@\n' | sort)" "$INSTALL_BEFORE"
expect "game: the run's login servers"                 "$RUN/game.log" "args=/auth 127.0.0.1 /authNc 127.0.0.1"
expect "game: the account was taken out of the environment" "$RUN/game.log" "account_env=absent"
expect "guard: the refused connection is reported"     "$DIR/launcher_out.txt" "guard: the game tried to connect to 192.0.2.1 port 80, off the allowed networks: refused"
expect "guard: and is in summary.json"                 "$RUN/summary.json" "192.0.2.1 port 80"
PASSWORD=$(cat "$SECRETS/password" 2>/dev/null || true)
expect_true "the account command got a password"       test -n "$PASSWORD"
if [ -n "$PASSWORD" ] && grep -rqF -- "$PASSWORD" "$RUNS" "$DIR/launcher_out.txt"; then
    echo "FAIL the password is in: $(grep -rlF -- "$PASSWORD" "$RUNS" "$DIR/launcher_out.txt" | tr '\n' ' ')"; fail=1
else echo "ok   the password is in none of the run's files and not in the launcher's output"; fi

# --- the time limit ends a game that runs too long ---------------------------------------------------------------
rm -rf "$RUNS"
write_config "$DIR/launcher_limit.ini" "$AGENT_DLL" "$TEST_PREFIX" 3
started=$(date +%s)
PROBE_SLEEP_MS=60000 run_launcher "$DIR/launcher_limit.ini" "$DIR/launcher_limit_out.txt" --keep
took=$(( $(date +%s) - started ))
expect_equal "time limit: not passed (exit code 1)"    "$LAUNCHER_EXIT" "1"
expect "time limit: says so"                            "$DIR/launcher_limit_out.txt" "NOT PASSED: the time limit ran out at stage game_starting"
expect_true "time limit: ended well before the program's own 60 s" test "$took" -lt 40
# --keep left the view as the game saw it
KEPT=$(find "$RUNS" -mindepth 1 -maxdepth 1 -type d | head -1)/client
expect_equal "view: Patch/ links to the install's"     "$(readlink "$KEPT/Patch")" "$INSTALL/Patch"
expect_equal "view: the client's files are linked"     "$(readlink "$KEPT/Client64/bink2w64.dll")" "$CLIENT/bink2w64.dll"
expect_true "view: Client64/ is a folder of its own"   test -d "$KEPT/Client64" -a ! -L "$KEPT/Client64"
expect_true "view: no DXVK log is linked"              test ! -L "$KEPT/Client64/WildStar64_d3d11.log"
expect_true "view: the prefix copy is kept"            test -d "$(dirname "$KEPT")/wineprefix"
rm -rf "$(dirname "$KEPT")/wineprefix"
expect_equal "the install is still as it was"          "$(cd "$INSTALL" && find . -printf '%p %s %T@\n' | sort)" "$INSTALL_BEFORE"

# --- a file that is not the agent is refused before anything starts ---------------------------------------------
rm -rf "$RUNS"
write_config "$DIR/launcher_not_agent.ini" "$PROBE" "$TEST_PREFIX" 60
run_launcher "$DIR/launcher_not_agent.ini" "$DIR/launcher_not_agent_out.txt"
expect_equal "not the agent: refused (exit code 2)"    "$LAUNCHER_EXIT" "2"
expect "not the agent: says why"                        "$DIR/launcher_not_agent_out.txt" "is not the agent"
expect_true "not the agent: no run folder"              test ! -e "$RUNS"

# --- the player's own prefix is refused --------------------------------------------------------------------------
write_config "$DIR/launcher_players.ini" "$AGENT_DLL" "$WINEPREFIX" 60
run_launcher "$DIR/launcher_players.ini" "$DIR/launcher_players_out.txt"
expect_equal "player's prefix: refused (exit code 2)"  "$LAUNCHER_EXIT" "2"
expect "player's prefix: says why"                      "$DIR/launcher_players_out.txt" "is the prefix you play in"

if [ $fail -eq 0 ]; then echo "launcher: all checks passed"; else echo "launcher: FAILED"; fi
exit $fail
