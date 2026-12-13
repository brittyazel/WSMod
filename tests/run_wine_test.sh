#!/bin/bash
# run_wine_test.sh - integration test of the loader under Wine
#
# Integration test under Wine: proxy loads, entry hook fires, a byte patch applies, a
# wrong-bytes patch is refused, and a mod hooks a function. Uses a throwaway Wine prefix.
#
# Usage: run_wine_test.sh PROBE_EXE TEST_VERSION_DLL EXAMPLE_MOD_DLL WORKDIR
# (Meson passes the built files: meson test -C buildDir --suite wine)
#
# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

set -euo pipefail
[ $# -eq 4 ] || { echo "usage: $0 PROBE_EXE TEST_VERSION_DLL EXAMPLE_MOD_DLL WORKDIR" >&2; exit 2; }
PROBE=$(realpath "$1"); TEST_DLL=$(realpath "$2"); MOD_DLL=$(realpath "$3")
mkdir -p "$4"; DIR=$(realpath "$4")

NM=x86_64-w64-mingw32-nm
export WINEPREFIX="${WSMOD_WINEPREFIX:-$HOME/.cache/wsmod-wine-prefix}" WINEDEBUG=-all WINEARCH=win64 DISPLAY=
# Wine prefers its own built-in version.dll; make it load ours (the one next to probe.exe) first.
# Without this some Wine setups (e.g. a GitHub runner) never load the proxy.
export WINEDLLOVERRIDES="version=n,b"
mkdir -p "$WINEPREFIX"   # Wine does not create missing parent folders (a fresh CI runner has no ~/.cache)

rm -rf "$DIR"; mkdir -p "$DIR/wsmod/mods"

cp "$PROBE" "$DIR/probe.exe"
cp "$TEST_DLL" "$DIR/version.dll"

# RVA = address in the exe minus its preferred image base
rva() { printf '0x%X' $(( 0x$($NM "$DIR/probe.exe" | awk -v s="$1" '$3==s {print $1}') - 0x140000000 )); }
VALUE_RVA=$(rva probe_value); UNTOUCHED_RVA=$(rva probe_value_untouched); ADD_RVA=$(rva probe_add)

cat > "$DIR/wsmod/patches.ini" <<EOF
[patch value_41_to_42]            # mov eax,41 -> mov eax,42
rva    = $VALUE_RVA
expect = B8 29 00 00 00 C3
write  = B8 2A 00 00 00 C3

[patch wrong_build_is_refused]    # 'expect' is deliberately wrong: must NOT be applied
rva    = $UNTOUCHED_RVA
expect = B8 63 00 00 00 C3
write  = B8 00 00 00 00 C3
EOF

cp "$MOD_DLL" "$DIR/wsmod/mods/"
export WSMOD_TRACE_RVA="$ADD_RVA"   # tells example_trace_c which function to hook (Wine inherits it)

(cd "$DIR" && wine probe.exe | tr -d '\r' > stdout.txt)

fail=0
expect() { # description, file, fixed string
    if grep -qF -- "$3" "$2"; then echo "ok   $1"; else echo "FAIL $1 (missing: $3)"; fail=1; fi
}
expect "program output: patched function returns 42"       "$DIR/stdout.txt" "value=42"
expect "program output: refused patch left function alone" "$DIR/stdout.txt" "untouched=7"
expect "program output: hooked function still correct"     "$DIR/stdout.txt" "add=5"
if [ "$(grep -cvE '^[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9]{2}:[0-9]{2}:[0-9]{2}\.[0-9]{3} \[[0-9]+\] ' "$DIR/wsmod.log")" -eq 0 ]; then
    echo "ok   log: every line starts with a timestamp"; else echo "FAIL log: line without timestamp"; fail=1; fi
expect "log: entry hook ran the startup sequence"                "$DIR/wsmod.log"  "startup: WSMod 0.1.0, image base"
expect "log: patch applied"                                "$DIR/wsmod.log"  "patch 'value_41_to_42' (rva $VALUE_RVA): applied"
expect "log: mismatching patch skipped"                    "$DIR/wsmod.log"  "SKIPPED: bytes do not match"
expect "log: mod initialised"                              "$DIR/wsmod.log"  "mod 'example_trace_c.dll': initialised"
expect "log: hook ran and saw the call"                    "$DIR/wsmod.log"  "example_trace_c: f(2, 3) -> 5"
# --- "WildStar Custom Server" (wsmod/server.ini) ------------------------------------------------
# run 1 had no server.ini: the loader must have created it with the defaults and used Bezgelor
expect "server.ini created on first start"            "$DIR/wsmod.log"   "server: created wsmod\\server.ini with the default server (bezgelor.com)"
expect "server.ini default: server line"              "$DIR/wsmod/server.ini" "server               = bezgelor.com"
expect "server.ini default: language line"            "$DIR/wsmod/server.ini" "language             = en     # default en"
expect "server.ini default: realm line"               "$DIR/wsmod/server.ini" "realm_data_center_id = 9      # default 9"
expect "server.ini default: enabled option shown commented out" "$DIR/wsmod/server.ini" "# enabled = no"
expect "default: game sees /auth as argv[0]"          "$DIR/stdout.txt"  "argv0=/auth"
expect "default: game sees bezgelor.com as argv[1]"   "$DIR/stdout.txt"  "argv1=bezgelor.com"
expect "log: the command line shown"                  "$DIR/wsmod.log"   "server: the game will see command line: /auth bezgelor.com /authNc bezgelor.com"

run_again() { # $1 = name of the stdout file, the rest = arguments for probe.exe; the log is cleared first
    local out="$1"; shift
    rm -f "$DIR/wsmod.log"; (cd "$DIR" && wine probe.exe "$@" | tr -d '\r' > "$out")
}
DEFAULT_INI="$DIR/default_server.ini"; cp "$DIR/wsmod/server.ini" "$DEFAULT_INI"

# run 2: the user edits the file to their own server; the existing file must not be overwritten
printf '%s\n' 'server = test.example.org' 'language = en' > "$DIR/wsmod/server.ini"
run_again stdout2.txt
expect "edited: argv[0] is /auth"                     "$DIR/stdout2.txt" "argv0=/auth"
expect "edited: argv[1] is the custom server"         "$DIR/stdout2.txt" "argv1=test.example.org"
expect "edited: patches still apply"                  "$DIR/stdout2.txt" "value=42"
expect "edited: file was kept, not recreated"         "$DIR/wsmod/server.ini" "test.example.org"
if grep -qF "server: created" "$DIR/wsmod.log"; then echo "FAIL existing server.ini was recreated"; fail=1; else echo "ok   existing server.ini not recreated"; fi

# run 3: enabled = no -> the original command line
printf '%s\n' 'enabled = no' > "$DIR/wsmod/server.ini"
run_again stdout3.txt
expect "enabled = no: program name stays argv[0]"     "$DIR/stdout3.txt" "argv0=Z:"
expect "enabled = no: logged"                         "$DIR/wsmod.log"   "server: supplying arguments disabled by enabled = no"

# run 4: a broken file is refused and must not silently pick a server
printf '%s\n' 'server = bad host' > "$DIR/wsmod/server.ini"
run_again stdout4.txt
expect "broken file: program name stays argv[0]"      "$DIR/stdout4.txt" "argv0=Z:"
expect "broken file: rejected in the log"             "$DIR/wsmod.log"   "server: wsmod\\server.ini rejected"

# --- normal command-line arguments work, and server.ini only fills in what is missing ------------
cp "$DEFAULT_INI" "$DIR/wsmod/server.ini"      # the default file (Bezgelor) for the next runs

# run 5: arguments given normally (program name first) -> used as given, server.ini ignored
run_again stdout5.txt /auth custom.example.org /authNc custom.example.org
expect "args given: argv[0] is /auth"                "$DIR/stdout5.txt" "argv0=/auth"
expect "args given: their server is used"            "$DIR/stdout5.txt" "argv1=custom.example.org"
if grep -qF "bezgelor.com" "$DIR/stdout5.txt"; then echo "FAIL args given but server.ini was mixed in"; fail=1; else echo "ok   args given: server.ini not mixed in"; fi

# run 6: only an unrelated argument -> server.ini supplies the server, the argument is kept
run_again stdout6.txt /lang fr
expect "extra arg: server.ini supplies /auth"        "$DIR/stdout6.txt" "argv0=/auth"
expect "extra arg: Bezgelor from server.ini"         "$DIR/stdout6.txt" "argv1=bezgelor.com"
expect "extra arg: the caller's argument is kept"    "$DIR/stdout6.txt" "/lang fr"

# run 7: enabled = no must NOT break normal arguments (only the supplying is off)
printf '%s\n' 'enabled = no' > "$DIR/wsmod/server.ini"
run_again stdout7.txt /auth custom.example.org /authNc custom.example.org
expect "enabled = no + args: still works"            "$DIR/stdout7.txt" "argv1=custom.example.org"
expect "enabled = no + args: argv[0] is /auth"       "$DIR/stdout7.txt" "argv0=/auth"

if [ "$fail" -eq 0 ]; then
    echo "wine integration test passed"
else
    echo "--- wsmod.log"; cat "$DIR/wsmod.log"
    echo "--- stdout"; cat "$DIR"/stdout*.txt 2>/dev/null
    exit 1
fi
