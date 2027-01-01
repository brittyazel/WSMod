#!/bin/bash
# run_wine_test.sh - integration test of the loader under Wine
#
# Integration test under Wine: proxy loads, entry hook fires, and a mod hooks a function. Then probe.exe is run
# again with other settings.ini files and command lines: the settings files the loader creates, how they are read,
# and what each feature does at start-up.
# Uses a Wine prefix kept between runs (WSMOD_WINEPREFIX, else ~/.cache/wsmod-wine-prefix) and a fresh WORKDIR.
#
# Usage: run_wine_test.sh PROBE_EXE TEST_VERSION_DLL EXAMPLE_MOD_DLL WORKDIR ROUTER_TEST_EXE D3D11_HOOKS_TEST_EXE POSES_TEST_EXE VIEW_TEST_EXE BLOBS_TEST_EXE PREDICATION_TEST_EXE PASS_RUN_TEST_EXE GBUFFER_TEST_EXE FILTER_TEST_EXE LIMITS_TEST_EXE DEPTH_TEST_EXE NAMES_TEST_EXE LIGHTS_TEST_EXE BEAMS_TEST_EXE FILES_TEST_EXE CMAA2_TEST_EXE SHADOW_PASS_TEST_EXE LAST_FRAME_TEST_EXE OBJECT_LIST_TEST_EXE GODRAYS_TEST_EXE SSAO_TEST_EXE TERRAIN_TEST_EXE JOBS_TEST_EXE FAR_SEA_TEST_EXE TEXTURE_JOBS_TEST_EXE JOB_SIGNALS_TEST_EXE OCCLUSION_TEST_EXE SCRIPTS_TEST_EXE MEMORY_TEST_EXE DISTANCE_TEST_EXE LIMIT_TEST_EXE SENDER_TEST_EXE HDR_TEST_EXE GLOW_TEST_EXE CLOUDS_TEST_EXE
# (Meson passes the built files: meson test -C buildDir --suite wine)
#
# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

set -euo pipefail
[ $# -eq 39 ] || { echo "usage: $0 PROBE_EXE TEST_VERSION_DLL EXAMPLE_MOD_DLL WORKDIR ROUTER_TEST_EXE D3D11_HOOKS_TEST_EXE POSES_TEST_EXE VIEW_TEST_EXE BLOBS_TEST_EXE PREDICATION_TEST_EXE PASS_RUN_TEST_EXE GBUFFER_TEST_EXE FILTER_TEST_EXE LIMITS_TEST_EXE DEPTH_TEST_EXE NAMES_TEST_EXE LIGHTS_TEST_EXE BEAMS_TEST_EXE FILES_TEST_EXE CMAA2_TEST_EXE SHADOW_PASS_TEST_EXE LAST_FRAME_TEST_EXE OBJECT_LIST_TEST_EXE GODRAYS_TEST_EXE SSAO_TEST_EXE TERRAIN_TEST_EXE JOBS_TEST_EXE FAR_SEA_TEST_EXE TEXTURE_JOBS_TEST_EXE JOB_SIGNALS_TEST_EXE OCCLUSION_TEST_EXE SCRIPTS_TEST_EXE MEMORY_TEST_EXE DISTANCE_TEST_EXE LIMIT_TEST_EXE SENDER_TEST_EXE HDR_TEST_EXE GLOW_TEST_EXE CLOUDS_TEST_EXE" >&2; exit 2; }
PROBE=$(realpath "$1"); TEST_DLL=$(realpath "$2"); MOD_DLL=$(realpath "$3")
ROUTER_TEST=$(realpath "$5"); HOOKS_TEST=$(realpath "$6"); POSES_TEST=$(realpath "$7"); VIEW_TEST=$(realpath "$8"); BLOBS_TEST=$(realpath "$9")
PREDICATION_TEST=$(realpath "${10}"); PASS_RUN_TEST=$(realpath "${11}")
GBUFFER_TEST=$(realpath "${12}")
FILTER_TEST=$(realpath "${13}")
LIMITS_TEST=$(realpath "${14}")
DEPTH_TEST=$(realpath "${15}")
NAMES_TEST=$(realpath "${16}")
LIGHTS_TEST=$(realpath "${17}")
BEAMS_TEST=$(realpath "${18}")
FILES_TEST=$(realpath "${19}")
CMAA2_TEST=$(realpath "${20}")
HDR_TEST=$(realpath "${37}")
GLOW_TEST=$(realpath "${38}")
CLOUDS_TEST=$(realpath "${39}")
LAST_FRAME_TEST=$(realpath "${22}")
SHADOW_PASS_TEST=$(realpath "${21}")
OBJECT_LIST_TEST=$(realpath "${23}")
GODRAYS_TEST=$(realpath "${24}")
SSAO_TEST=$(realpath "${25}")
TERRAIN_TEST=$(realpath "${26}")
JOBS_TEST=$(realpath "${27}")
FAR_SEA_TEST=$(realpath "${28}")
TEXTURE_JOBS_TEST=$(realpath "${29}")
JOB_SIGNALS_TEST=$(realpath "${30}")
OCCLUSION_TEST=$(realpath "${31}")
SCRIPTS_TEST=$(realpath "${32}")
MEMORY_TEST=$(realpath "${33}")
DISTANCE_TEST=$(realpath "${34}")
LIMIT_TEST=$(realpath "${35}")
SENDER_TEST=$(realpath "${36}")
mkdir -p "$4"; DIR=$(realpath "$4")

NM=x86_64-w64-mingw32-nm
export WINEPREFIX="${WSMOD_WINEPREFIX:-$HOME/.cache/wsmod-wine-prefix}" WINEDEBUG=-all WINEARCH=win64 DISPLAY=
# Wine prefers its own built-in version.dll; make it load ours (the one next to probe.exe) first.
# Without this some Wine setups (e.g. a GitHub runner) never load the proxy.
export WINEDLLOVERRIDES="version=n,b;winedbg.exe=d" # no debugger: a test that crashes fails, and does not wait for one
mkdir -p "$WINEPREFIX"   # Wine does not create missing parent folders (a fresh CI runner has no ~/.cache)

rm -rf "$DIR"; mkdir -p "$DIR/wsmod/mods"

cp "$PROBE" "$DIR/probe.exe"
cp "$TEST_DLL" "$DIR/version.dll"

# Prints the RVA of a function in probe.exe, in hex: its address (from nm) minus the preferred image base.
# $1 = the function's symbol name
rva() { printf '0x%X' $(( 0x$($NM "$DIR/probe.exe" | awk -v s="$1" '$3==s {print $1}') - 0x140000000 )); }
ADD_RVA=$(rva probe_add)

cp "$MOD_DLL" "$DIR/wsmod/mods/"
export WSMOD_TRACE_RVA="$ADD_RVA"   # tells example_trace_c which function to hook (Wine inherits it)

(cd "$DIR" && wine probe.exe | tr -d '\r' > stdout.txt)

fail=0
# Checks that a file contains a fixed string; prints "ok" or "FAIL" with the description, and sets fail on failure.
# $1 = description, $2 = file, $3 = the fixed string
expect() {
    if grep -qF -- "$3" "$2"; then echo "ok   $1"; else echo "FAIL $1 (missing: $3)"; fail=1; fi
}
# Checks that the line right after "[section]" in a file is the one given; prints "ok" or "FAIL", sets fail on failure.
# $1 = description, $2 = file, $3 = section name, $4 = the line that must come right after [section]
expect_first_setting() {
    if [ "$(awk -v h="[$3]" '$0 == h { getline; print; exit }' "$2")" = "$4" ]; then echo "ok   $1"; else echo "FAIL $1 ($3 does not start with: $4)"; fail=1; fi
}
(wine "$FILES_TEST" "$(winepath -w "$DIR/switches")" || true) | tr -d '\r' > "$DIR/file_switches.txt"
cat "$DIR/file_switches.txt"
expect "platform/files: its own tests of the switches pass" "$DIR/file_switches.txt" "all tests passed"
(wine "$ROUTER_TEST" || true) | tr -d '\r' > "$DIR/router.txt"
cat "$DIR/router.txt"
expect "parallel_draws/router: its own tests pass"        "$DIR/router.txt" "all tests passed"
(wine "$HOOKS_TEST" || true) | tr -d '\r' > "$DIR/d3d11_hooks.txt"
cat "$DIR/d3d11_hooks.txt"
expect "d3d11/hooks: its own tests pass"                  "$DIR/d3d11_hooks.txt" "all tests passed"
(wine "$POSES_TEST" || true) | tr -d '\r' > "$DIR/pose_cull.txt"
cat "$DIR/pose_cull.txt"
expect "pose_cull: its own tests pass"               "$DIR/pose_cull.txt" "all tests passed"
(wine "$VIEW_TEST" || true) | tr -d '\r' > "$DIR/scene_view.txt"
cat "$DIR/scene_view.txt"
expect "game/scene_view: its own tests pass"              "$DIR/scene_view.txt" "all tests passed"
(wine "$BLOBS_TEST" || true) | tr -d '\r' > "$DIR/blob_draws.txt"
cat "$DIR/blob_draws.txt"
expect "shadows/blob_draws: its own tests pass"           "$DIR/blob_draws.txt" "all tests passed"
(wine "$SSAO_TEST" || true) | tr -d '\r' > "$DIR/ssao.txt"
cat "$DIR/ssao.txt"
expect "ssao: its own tests pass"                         "$DIR/ssao.txt" "all tests passed"

(wine "$GODRAYS_TEST" || true) | tr -d '\r' > "$DIR/godrays.txt"
cat "$DIR/godrays.txt"
expect "godrays: its own tests pass"                      "$DIR/godrays.txt" "all tests passed"

(wine "$OBJECT_LIST_TEST" || true) | tr -d '\r' > "$DIR/object_list.txt"
cat "$DIR/object_list.txt"
expect "distance_render/object_list: its own tests pass"  "$DIR/object_list.txt" "all tests passed"

(wine "$FAR_SEA_TEST" || true) | tr -d '\r' > "$DIR/far_sea.txt"
cat "$DIR/far_sea.txt"
expect "distance_render/far_sea: its own tests pass"      "$DIR/far_sea.txt" "all tests passed"

(wine "$LIMITS_TEST" || true) | tr -d '\r' > "$DIR/square_limits.txt"
cat "$DIR/square_limits.txt"
expect "foliage/square_limits: its own tests pass"        "$DIR/square_limits.txt" "all tests passed"
(wine "$DEPTH_TEST" || true) | tr -d '\r' > "$DIR/scene_depth.txt"
cat "$DIR/scene_depth.txt"
expect "occlusion_cull/scene_depth: its own tests pass"   "$DIR/scene_depth.txt" "all tests passed"
(wine "$OCCLUSION_TEST" || true) | tr -d '\r' > "$DIR/occlusion_cull.txt"
cat "$DIR/occlusion_cull.txt"
expect "occlusion_cull: its own tests pass"               "$DIR/occlusion_cull.txt" "all tests passed"
(wine "$LIGHTS_TEST" || true) | tr -d '\r' > "$DIR/game_lights.txt"
cat "$DIR/game_lights.txt"
expect "lighting/game_lights: its own tests pass"         "$DIR/game_lights.txt" "all tests passed"
(wine "$NAMES_TEST" || true) | tr -d '\r' > "$DIR/asset_names.txt"
cat "$DIR/asset_names.txt"
expect "asset_names: its own tests pass"                  "$DIR/asset_names.txt" "all tests passed"
(wine "$TERRAIN_TEST" || true) | tr -d '\r' > "$DIR/terrain_detail.txt"
cat "$DIR/terrain_detail.txt"
expect "terrain_detail: its own tests pass"               "$DIR/terrain_detail.txt" "all tests passed"
(wine "$JOBS_TEST" || true) | tr -d '\r' > "$DIR/job_workers.txt"
cat "$DIR/job_workers.txt"
expect "job_workers: its own tests pass"                  "$DIR/job_workers.txt" "all tests passed"
(wine "$TEXTURE_JOBS_TEST" || true) | tr -d '\r' > "$DIR/texture_jobs.txt"
cat "$DIR/texture_jobs.txt"
expect "texture_jobs: its own tests pass"                 "$DIR/texture_jobs.txt" "all tests passed"
(wine "$JOB_SIGNALS_TEST" || true) | tr -d '\r' > "$DIR/job_signals.txt"
cat "$DIR/job_signals.txt"
expect "job_signals: its own tests pass"                  "$DIR/job_signals.txt" "all tests passed"
(wine "$SCRIPTS_TEST" || true) | tr -d '\r' > "$DIR/script_checks.txt"
cat "$DIR/script_checks.txt"
expect "script_checks: its own tests pass"                "$DIR/script_checks.txt" "all tests passed"
(wine "$PREDICATION_TEST" || true) | tr -d '\r' > "$DIR/predication.txt"
cat "$DIR/predication.txt"
expect "d3d11/predication: its own tests pass"            "$DIR/predication.txt" "all tests passed"
(wine "$PASS_RUN_TEST" || true) | tr -d '\r' > "$DIR/pass_run.txt"
cat "$DIR/pass_run.txt"
expect "game/pass_run: its own tests pass"                "$DIR/pass_run.txt" "all tests passed"
(wine "$GBUFFER_TEST" || true) | tr -d '\r' > "$DIR/lighting_gbuffer.txt"
cat "$DIR/lighting_gbuffer.txt"
expect "d3d11/lighting_gbuffer: its own tests pass"       "$DIR/lighting_gbuffer.txt" "all tests passed"
(wine "$MEMORY_TEST" || true) | tr -d '\r' > "$DIR/video_memory.txt"
cat "$DIR/video_memory.txt"
expect "d3d11/video_memory: its own tests pass"           "$DIR/video_memory.txt" "all tests passed"
(wine "$DISTANCE_TEST" || true) | tr -d '\r' > "$DIR/distance_render.txt"
cat "$DIR/distance_render.txt"
expect "distance_render: its own tests pass"              "$DIR/distance_render.txt" "all tests passed"
(wine "$LIMIT_TEST" || true) | tr -d '\r' > "$DIR/request_limit.txt"
cat "$DIR/request_limit.txt"
expect "custom_server/request_limit: its own tests pass"  "$DIR/request_limit.txt" "all tests passed"
(wine "$SENDER_TEST" || true) | tr -d '\r' > "$DIR/report_sender.txt"
cat "$DIR/report_sender.txt"
expect "custom_server/report_sender: its own tests pass"  "$DIR/report_sender.txt" "all tests passed"
(wine "$CMAA2_TEST" || true) | tr -d '\r' > "$DIR/cmaa2_passes.txt"
cat "$DIR/cmaa2_passes.txt"
expect "cmaa2/cmaa2_passes: its own tests pass"      "$DIR/cmaa2_passes.txt" "all tests passed"

# 12b. how lighting shows frames in HDR
(wine "$HDR_TEST" || true) | tr -d '\r' > "$DIR/hdr_output.txt"
cat "$DIR/hdr_output.txt"
expect "lighting/hdr_output: its own tests pass"     "$DIR/hdr_output.txt" "all tests passed"
(wine "$GLOW_TEST" || true) | tr -d '\r' > "$DIR/surface_glow.txt"
cat "$DIR/surface_glow.txt"
expect "lighting/surface_glow: its own tests pass"   "$DIR/surface_glow.txt" "all tests passed"
(wine "$CLOUDS_TEST" || true) | tr -d '\r' > "$DIR/clouds.txt"
cat "$DIR/clouds.txt"
expect "game/clouds: its own tests pass"             "$DIR/clouds.txt" "all tests passed"
(wine "$LAST_FRAME_TEST" || true) | tr -d '\r' > "$DIR/last_frame.txt"
cat "$DIR/last_frame.txt"
expect "cmaa2/last_frame: its own tests pass"        "$DIR/last_frame.txt" "all tests passed"
(wine "$BEAMS_TEST" || true) | tr -d '\r' > "$DIR/beam_passes.txt"
cat "$DIR/beam_passes.txt"
expect "godrays/beam_passes: its own tests pass"         "$DIR/beam_passes.txt" "all tests passed"
(wine "$FILTER_TEST" || true) | tr -d '\r' > "$DIR/shadow_filter.txt"
cat "$DIR/shadow_filter.txt"
expect "shadows/shadow_filter: its own tests pass"        "$DIR/shadow_filter.txt" "all tests passed"
(wine "$SHADOW_PASS_TEST" || true) | tr -d '\r' > "$DIR/shadow_pass.txt"
cat "$DIR/shadow_pass.txt"
expect "shadows/shadow_pass: its own tests pass"          "$DIR/shadow_pass.txt" "all tests passed"
expect "program output: hooked function still correct"     "$DIR/stdout.txt" "add=5"
if [ "$(grep -cvE '^[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9]{2}:[0-9]{2}:[0-9]{2}\.[0-9]{3} \[[0-9]+\] ' "$DIR/wsmod.log")" -eq 0 ]; then
    echo "ok   log: every line starts with a timestamp"; else echo "FAIL log: line without timestamp"; fail=1; fi
# the startup line, with whatever version the build carries (meson.build's), as long as one reached the DLL
if grep -qE 'startup: WSMod [^ ,]+, image base' "$DIR/wsmod.log" && ! grep -qF 'startup: WSMod unknown,' "$DIR/wsmod.log"; then
    echo "ok   log: entry hook ran the startup sequence, with the build's version"
else echo "FAIL log: no startup line with a version"; fail=1; fi
expect "log: mod initialized"                              "$DIR/wsmod.log"  "mod 'example_trace_c.dll': initialized"
expect "log: hook ran and saw the call"                    "$DIR/wsmod.log"  "example_trace_c: f(2, 3) -> 5"
# Checks that a file does not contain a fixed string; prints "ok" or "FAIL", and sets fail on failure.
# $1 = description, $2 = file, $3 = the fixed string that must be absent
expect_not() {
    if grep -qF -- "$3" "$2"; then echo "FAIL $1 (found: $3)"; fail=1; else echo "ok   $1"; fi
}
# Runs probe.exe again in WORKDIR, saving its output, after deleting wsmod.log and (unless KEEP_DIAGNOSTICS is set)
# diagnostics.ini.
# $1 = name of the stdout file (in WORKDIR), the rest = arguments for probe.exe
# Puts the version line a settings file starts with ("# WSMod <version> settings") at the top of one written by hand
# without it, after a UTF-8 byte order mark if it has one, so the loader takes it as this version's and does not
# update it. Does nothing to a file that has it, or to anything that is not a file.
# $1 = the file
tag_file() {
    [ -f "$1" ] || return 0
    sed -n '1{/^\(\xef\xbb\xbf\)\?# WSMod [0-9]/q1}' "$1" || return 0
    sed -i "1s/^\(\xef\xbb\xbf\)\?/\1# WSMod $VERSION settings\n/" "$1"
}
run_again() {
    local out="$1"; shift
    # diagnostics.ini goes too unless KEEP_DIAGNOSTICS is set: each run makes it anew from settings.ini (the values an
    # older settings.ini sets are carried over), so a run's settings.ini says what it means even for the diagnostics
    [ -n "${KEEP_DIAGNOSTICS:-}" ] || rm -f "$DIAGNOSTICS"
    # a file written by hand is this version's, unless UNTAGGED is set (to test an update)
    if [ -z "${UNTAGGED:-}" ]; then tag_file "$SETTINGS"; tag_file "$DIAGNOSTICS"; fi
    rm -f "$DIR/wsmod.log"; (cd "$DIR" && wine probe.exe "$@" | tr -d '\r' > "$out")
}
SETTINGS="$DIR/wsmod/settings.ini"
DIAGNOSTICS="$DIR/wsmod/diagnostics.ini"

# --- wsmod/settings.ini and diagnostics.ini: created on first start, one section per feature in one of them --------
# run 1 had neither file: the loader must have created both from the features' defaults
expect "settings.ini created on first start"          "$DIR/wsmod.log"   "settings: created wsmod\\settings.ini with the default settings"
expect "diagnostics.ini created on first start"       "$DIR/wsmod.log"   "settings: created wsmod\\diagnostics.ini with the default settings"
expect_not "settings.ini has no diagnostic feature"   "$SETTINGS" "[stack_dump]"
expect_not "settings.ini has no debugging key"        "$SETTINGS" "debug_"
expect "diagnostics.ini has ssao's debugging keys"    "$DIAGNOSTICS" "debug_show_ao = no"
expect "diagnostics.ini has parallel_draws' debugging keys" "$DIAGNOSTICS" "debug_log_passes = no"
expect "diagnostics.ini has pose_cull' debugging key" "$DIAGNOSTICS" "how many poses and characters were left out"
expect "diagnostics.ini has custom_server's debugging key" "$DIAGNOSTICS" "debug_dump_errors = no"
expect_not "diagnostics.ini has no player setting"     "$DIAGNOSTICS" "direct_light_percent"
diag_banners=$(grep -E '^# (DIAGNOSTICS|DEBUGGING):' "$DIAGNOSTICS" | cut -d: -f1 | tr -d '# ' | tr '\n' ' ')
if [ "$diag_banners" = "DIAGNOSTICS DEBUGGING " ]; then echo "ok   diagnostics.ini: the diagnostics, then the debugging keys"
else echo "FAIL diagnostics.ini: the banners are $diag_banners"; fail=1; fi
expect "settings.ini has an [args_fixer] section"      "$SETTINGS" "[args_fixer]"
expect "settings.ini has a [custom_server] section"   "$SETTINGS" "[custom_server]"
expect "diagnostics.ini has a [stack_dump] section"      "$DIAGNOSTICS" "[stack_dump]"
expect "diagnostics.ini has an [event_tracer] section"    "$DIAGNOSTICS" "[event_tracer]"
expect "diagnostics.ini has a [sender_tracer] section"    "$DIAGNOSTICS" "[sender_tracer]"
expect "diagnostics.ini has a [message_injector] section" "$DIAGNOSTICS" "[message_injector]"
expect "diagnostics.ini has a [packet_log] section"       "$DIAGNOSTICS" "[packet_log]"
order=$(grep -E '^\[' "$SETTINGS" | tr -d '[]' | head -13 | tr '\n' ' ')
if [ "$order" = "custom_server args_fixer patch_times shadows ssao cmaa2 terrain_detail foliage lighting distance_render lod godrays skybox " ]; then echo "ok   settings.ini: the server's sections, then the graphics', come first"
else echo "FAIL settings.ini: the first sections are $order"; fail=1; fi
banners=$(grep -E '^# (SERVER|GRAPHICS|GAMEPLAY|PERFORMANCE|FIXES|DIAGNOSTICS):' "$SETTINGS" | cut -d: -f1 | tr -d '# ' | tr '\n' ' ')
if [ "$banners" = "SERVER GRAPHICS GAMEPLAY PERFORMANCE FIXES " ]; then echo "ok   settings.ini: a banner above each group, in order"
else echo "FAIL settings.ini: the banners are $banners"; fail=1; fi
before_graphics=$(sed -n '/^# GRAPHICS:/q;/^\[/p' "$SETTINGS" | tr -d '[]' | tr '\n' ' ')
if [ "$before_graphics" = "custom_server args_fixer patch_times " ]; then echo "ok   settings.ini: the graphics banner comes after the server's sections"
else echo "FAIL settings.ini: before the graphics banner: $before_graphics"; fail=1; fi
expect "settings.ini default: auth line"             "$SETTINGS" "auth = bezgelor.com"
expect "settings.ini default: auth_nc line"          "$SETTINGS" "auth_nc ="
expect "settings.ini default: patcher line"          "$SETTINGS" "patcher ="
expect "settings.ini default: settings_folder line"  "$SETTINGS" "settings_folder = WildStar"
expect "settings.ini default: the banners follow auth" "$SETTINGS" "banners ="
expect_not "settings.ini default: url_mapper is gone" "$SETTINGS" "url_mapper"
expect "log: custom_server says where all leads"      "$DIR/wsmod.log" "custom_server: the server is bezgelor.com; banners from http://bezgelor.com/banners/, crash reports to http://bezgelor.com/errors.php, the website is http://bezgelor.com/"
expect "custom_server refuses a different build's table" "$DIR/wsmod.log" "custom_server: the code that looks the servers up is not the build this knows"
expect "custom_server refuses a different build's crash reports" "$DIR/wsmod.log" "custom_server: the code that sends crash reports is not the build this knows"
expect "custom_server refuses a different build's buttons" "$DIR/wsmod.log" "custom_server: the code of the store's buttons is not the build this knows"
expect_first_setting "settings.ini default: parallel_draws starts with enabled = yes" "$SETTINGS" parallel_draws "enabled = yes"
expect "settings.ini default: language line"         "$SETTINGS" "language = en"
expect "settings.ini default: realm line"            "$SETTINGS" "realm_data_center_id = 9"
expect "settings.ini default: custom_args shown, empty" "$SETTINGS" "custom_args ="
expect_first_setting "settings.ini default: custom_server starts with enabled = yes" "$SETTINGS" custom_server "enabled = yes"
expect_first_setting "settings.ini default: args_fixer starts with enabled = yes" "$SETTINGS" args_fixer "enabled = yes"
expect_first_setting "settings.ini default: patch_times starts with enabled = yes" "$SETTINGS" patch_times "enabled = yes"
expect "log: args_fixer ran"                          "$DIR/wsmod.log" "feature: args_fixer"
expect "log: custom_server ran"                       "$DIR/wsmod.log" "feature: custom_server"
expect_first_setting "diagnostics.ini default: stack_dump starts with enabled = no" "$DIAGNOSTICS" stack_dump "enabled = no"
expect "log: stack_dump is off, as the file says"     "$DIR/wsmod.log"   "feature: stack_dump disabled by diagnostics.ini"
expect_not "off by default: stack_dump started no watcher" "$DIR/wsmod.log" "stack_dump: watching"
expect_first_setting "diagnostics.ini default: event_tracer starts with enabled = no" "$DIAGNOSTICS" event_tracer "enabled = no"
expect_first_setting "diagnostics.ini default: sender_tracer starts with enabled = no" "$DIAGNOSTICS" sender_tracer "enabled = no"
expect_first_setting "diagnostics.ini default: packet_log starts with enabled = no" "$DIAGNOSTICS" packet_log "enabled = no"
expect "diagnostics.ini default: packet_log options shown with their values" "$DIAGNOSTICS" "dump_bytes = 32"
expect "diagnostics.ini default: packet_log shows the full and skip lists" "$DIAGNOSTICS" "skip ="
expect "log: packet_log is off, as the file says"     "$DIR/wsmod.log"   "feature: packet_log disabled by diagnostics.ini"
expect_not "off by default: packet_log hooked nothing" "$DIR/wsmod.log"  "packet_log: logging"
expect_first_setting "diagnostics.ini default: message_injector starts with enabled = no" "$DIAGNOSTICS" message_injector "enabled = no"
expect_first_setting "settings.ini default: ssao starts with enabled = yes" "$SETTINGS" ssao "enabled = yes"
expect_first_setting "settings.ini default: shadows starts with enabled = yes" "$SETTINGS" shadows "enabled = yes"
expect_first_setting "settings.ini default: cmaa2 starts with enabled = yes" "$SETTINGS" cmaa2 "enabled = yes"
expect_first_setting "settings.ini default: terrain_detail starts with enabled = yes" "$SETTINGS" terrain_detail "enabled = yes"
expect_first_setting "settings.ini default: foliage starts with enabled = yes" "$SETTINGS" foliage "enabled = yes"
expect_first_setting "diagnostics.ini default: light_probe starts with enabled = no" "$DIAGNOSTICS" light_probe "enabled = no"
expect_first_setting "diagnostics.ini default: time_of_day starts with enabled = no" "$DIAGNOSTICS" time_of_day "enabled = no"
expect_first_setting "settings.ini default: asset_names starts with enabled = yes" "$SETTINGS" asset_names "enabled = yes"
expect_first_setting "settings.ini default: sky_seams starts with enabled = yes" "$SETTINGS" sky_seams "enabled = yes"
expect_first_setting "settings.ini default: flat_water starts with enabled = yes" "$SETTINGS" flat_water "enabled = yes"
expect_first_setting "settings.ini default: steady_wind starts with enabled = yes" "$SETTINGS" steady_wind "enabled = yes"
expect_first_setting "settings.ini default: addon_sizes starts with enabled = yes" "$SETTINGS" addon_sizes "enabled = yes"
expect_first_setting "settings.ini default: item_icons starts with enabled = yes" "$SETTINGS" item_icons "enabled = yes"
expect_first_setting "settings.ini default: wide_map starts with enabled = yes" "$SETTINGS" wide_map "enabled = yes"
expect_first_setting "settings.ini default: map_zoom starts with enabled = yes" "$SETTINGS" map_zoom "enabled = yes"
expect_first_setting "settings.ini default: autoloot starts with enabled = no" "$SETTINGS" autoloot "enabled = no"
expect "settings.ini default: autoloot leaves groups alone" "$SETTINGS" "in_groups = no"
expect_first_setting "settings.ini default: sky_reflections starts with enabled = yes" "$SETTINGS" sky_reflections "enabled = yes"
expect "diagnostics.ini has asset_names' debugging key" "$DIAGNOSTICS" "debug_log_missing = no"
expect_first_setting "settings.ini default: lighting starts with enabled = yes" "$SETTINGS" lighting "enabled = yes"
expect_not "settings.ini default: how the light looks is not a setting" "$SETTINGS" "sun_from_sky_percent"
expect_first_setting "settings.ini default: godrays starts with enabled = yes" "$SETTINGS" godrays "enabled = yes"
expect_first_setting "settings.ini default: distance_render starts with enabled = yes" "$SETTINGS" distance_render "enabled = yes"
expect_first_setting "settings.ini default: lod starts with enabled = yes" "$SETTINGS" lod "enabled = yes"
expect_first_setting "settings.ini default: skybox starts with enabled = yes" "$SETTINGS" skybox "enabled = yes"
expect "diagnostics.ini has lighting's debugging key" "$DIAGNOSTICS" "debug_tune = no"
expect_not "diagnostics.ini default: a key that lighting has no more is not in it" "$DIAGNOSTICS" "debug_show_clipped"
expect_not "diagnostics.ini default: lighting's settings are not in it" "$DIAGNOSTICS" "bloom_limit_percent"
expect "settings.ini default: ssao options shown with their values" "$SETTINGS" "strength = 250"
expect_not "settings.ini default: ssao's share of direct light is not a setting" "$SETTINGS" "direct_light_percent"
expect_not "settings.ini default: how dark shadows are is not a setting" "$SETTINGS" "shadow_darkness_percent"
expect_not "settings.ini default: ssao's fixed radius is not a setting" "$SETTINGS" "radius_cm"
expect_not "settings.ini default: ssao has no detail_strength any more" "$SETTINGS" "detail_strength"
expect "diagnostics.ini default: message_injector options shown with their values" "$DIAGNOSTICS" "deliver = no"
expect "log: message_injector is off, as the file says" "$DIR/wsmod.log" "feature: message_injector disabled by diagnostics.ini"
expect_not "off by default: message_injector watched nothing" "$DIR/wsmod.log" "message_injector: watching"
expect "diagnostics.ini default: event_tracer options shown with their values" "$DIAGNOSTICS" "log_messages = no"
expect "diagnostics.ini default: sender_tracer option shown with its value" "$DIAGNOSTICS" "stack = no"
for f in "$SETTINGS" "$DIAGNOSTICS"; do
if grep -qE '^# ?[a-z_0-9]+ = ' "$f" && grep -E '^# ?[a-z_0-9]+ = ' "$f" | grep -qvE '^# (yes|no) = '; then
    echo "FAIL $(basename "$f") default: a setting is commented out: $(grep -E '^# ?[a-z_0-9]+ = ' "$f" | grep -vE '^# (yes|no) = ' | head -1)"; fail=1
else echo "ok   $(basename "$f") default: no setting is commented out"; fi
done
expect "log: event_tracer is off, as the file says"   "$DIR/wsmod.log"   "feature: event_tracer disabled by diagnostics.ini"
expect "log: sender_tracer is off, as the file says"  "$DIR/wsmod.log"   "feature: sender_tracer disabled by diagnostics.ini"
expect_not "off by default: event_tracer hooked nothing" "$DIR/wsmod.log" "event_tracer: logging"
expect_not "off by default: sender_tracer hooked nothing" "$DIR/wsmod.log" "sender_tracer: logging"
expect "default: game sees /auth as argv[0]"          "$DIR/stdout.txt"  "argv0=/auth"
expect "default: game sees bezgelor.com as argv[1]"   "$DIR/stdout.txt"  "argv1=bezgelor.com"
expect "log: the command line shown"                  "$DIR/wsmod.log"   "command line: the game will see: /auth bezgelor.com /authNc bezgelor.com"
DEFAULT_INI="$DIR/default_settings.ini"; cp "$SETTINGS" "$DEFAULT_INI"
DEFAULT_DIAGNOSTICS="$DIR/default_diagnostics.ini"; cp "$DIAGNOSTICS" "$DEFAULT_DIAGNOSTICS"
# the version the files say they were made by: the first line, "# WSMod <version> settings"
VERSION=$(awk 'NR == 1 { print $3; exit }' "$DEFAULT_INI")
if head -1 "$DEFAULT_INI" | grep -qE '^# WSMod [0-9][^ ]* settings$'; then echo "ok   settings.ini: starts with the version that made it ($VERSION)"
else echo "FAIL settings.ini: no version line first: $(head -1 "$DEFAULT_INI")"; fail=1; fi
if head -1 "$DEFAULT_DIAGNOSTICS" | grep -qF "# WSMod $VERSION diagnostics"; then echo "ok   diagnostics.ini: starts with the same version"
else echo "FAIL diagnostics.ini: no version line first: $(head -1 "$DEFAULT_DIAGNOSTICS")"; fail=1; fi

# run 1b: the default file, read back, is accepted without a single warning
KEEP_DIAGNOSTICS=1 run_again stdout1b.txt
expect "default file read back: Bezgelor again"       "$DIR/stdout1b.txt" "argv1=bezgelor.com"
expect_not "default file read back: no warnings"      "$DIR/wsmod.log"   "unknown"
expect_not "default file read back: nothing overridden" "$DIR/wsmod.log" "which is used"
expect_not "default file read back: not recreated"    "$DIR/wsmod.log"   "settings: created"
expect_not "default file read back: not rejected"     "$DIR/wsmod.log"   "rejected"

# --- diagnostics.ini: made from what an older settings.ini set, then the one that counts ---------------------
# run 1c: an older settings.ini, with a diagnostic on and a debugging key set, and no diagnostics.ini yet: the new
# diagnostics.ini keeps both, and they take effect
printf '%s\n' '[stack_dump]' 'enabled = yes' '[ssao]' 'enabled = yes' 'debug_log_cost = yes' > "$SETTINGS"
run_again stdout1c.txt
expect "carried over: stack_dump on in the new diagnostics.ini" "$DIAGNOSTICS" "enabled = yes"
expect "carried over: debug_log_cost kept"            "$DIAGNOSTICS" "debug_log_cost = yes"
expect "carried over: stack_dump runs"                "$DIR/wsmod.log"   "stack_dump: watching"
expect "carried over: ssao reads debug_log_cost"      "$DIR/wsmod.log"   "debug_log_cost"
# run 1d: diagnostics.ini is kept and edited: its value wins over settings.ini's, and the log says so
sed -i 's/^debug_log_cost = yes$/debug_log_cost = no/' "$DIAGNOSTICS"
KEEP_DIAGNOSTICS=1 run_again stdout1d.txt
expect "diagnostics.ini wins: the difference logged"  "$DIR/wsmod.log"   "settings: [ssao] debug_log_cost is yes in settings.ini (line 6) but no in diagnostics.ini"
expect_not "diagnostics.ini wins: ssao does not log its cost" "$DIR/wsmod.log" ", debug_log_cost"

# --- an update: files another WSMod made are kept as backups and made anew, with the player's values -------------
# run 1e: a settings.ini and a diagnostics.ini from before versions were written: ssao switched off and a server set
# by the player, parallel_draws at its old default (off), a feature that has another name now switched off, a section no
# feature has any more
rm -f "$DIR"/wsmod/*.bak
printf '%s\n' '# WSMod settings' '[ssao]' 'enabled = no' '[parallel_draws]' 'enabled = no' '[lighting]' 'enabled = no' '[terrain_fine_detail]' 'enabled = no' '[custom_server]' \
    'auth = old.example.org' 'auth_nc = bezgelor.com' 'settings_key = Mine' 'language = de' \
    '[url_mapper]' 'enabled = yes' 'replace = a -> b' '[gone_feature]' 'x = 1' > "$SETTINGS"
printf '%s\n' '# WSMod diagnostics' '[stack_dump]' 'enabled = yes' > "$DIAGNOSTICS"
UNTAGGED=1 KEEP_DIAGNOSTICS=1 run_again stdout1e.txt
expect "update: the old settings.ini kept as a backup"   "$SETTINGS.unversioned.bak"    "auth = old.example.org"
expect "update: the old diagnostics.ini kept as a backup" "$DIAGNOSTICS.unversioned.bak" "[stack_dump]"
expect "update: the new settings.ini says its version"   "$SETTINGS"    "# WSMod $VERSION settings"
expect "update: the new diagnostics.ini says its version" "$DIAGNOSTICS" "# WSMod $VERSION diagnostics"
expect_first_setting "update: ssao stays off, the player's choice" "$SETTINGS" ssao "enabled = no"
expect_first_setting "update: parallel_draws takes its new default" "$SETTINGS" parallel_draws "enabled = yes"
expect_first_setting "update: lighting takes its new default" "$SETTINGS" lighting "enabled = yes"
expect_first_setting "update: terrain_detail stays off, by its old name" "$SETTINGS" terrain_detail "enabled = no"
expect_not "update: the old name is gone"                "$SETTINGS" "terrain_fine_detail"
expect "update: the player's server kept"                "$SETTINGS"    "auth = old.example.org"
expect "update: and used"                                "$DIR/stdout1e.txt" "argv1=old.example.org"
expect "update: the second server follows the first now" "$DIR/stdout1e.txt" "/authNc old.example.org"
expect "update: settings_key is gone, its default taken" "$SETTINGS"    "settings_folder = WildStar"
expect_not "update: url_mapper is left out"              "$SETTINGS"    "replace ="
expect_not "update: a section no feature has is left out" "$SETTINGS"   "gone_feature"
expect_first_setting "update: stack_dump stays on" "$DIAGNOSTICS" stack_dump "enabled = yes"
expect "update: settings.ini's logged, with what was kept" "$DIR/wsmod.log" \
    "settings: wsmod\\settings.ini was from an older version: kept as settings.ini.unversioned.bak, and a new one made for $VERSION with your settings carried over (4 differ from the defaults; 3 old defaults replaced by new ones)"
expect "update: diagnostics.ini's logged" "$DIR/wsmod.log" \
    "settings: wsmod\\diagnostics.ini was from an older version: kept as diagnostics.ini.unversioned.bak"
# run 1f: started again, the files are this version's: nothing is updated
KEEP_DIAGNOSTICS=1 run_again stdout1f.txt
expect_not "update: once only"                           "$DIR/wsmod.log" "kept as"
expect "update: the server still the player's"           "$DIR/stdout1f.txt" "argv1=old.example.org"
# run 1g: a settings.ini from another named version, whose backup name is taken: the next free one
sed -i "1s/.*/# WSMod 0.0.1 settings/" "$SETTINGS"; : > "$SETTINGS.0.0.1.bak"
KEEP_DIAGNOSTICS=1 run_again stdout1g.txt
expect "update: from a named version, the next free backup name" "$DIR/wsmod.log" \
    "settings: wsmod\\settings.ini was from 0.0.1: kept as settings.ini.0.0.1.2.bak"
expect_first_setting "update: ssao still off" "$SETTINGS" ssao "enabled = no"
rm -f "$DIR"/wsmod/*.bak
# run 1h: an older settings.ini with a mistake in it (a line that is no setting) is left as it is and rejected: the
# defaults must not take the place of the player's server
printf '%s\n' '# WSMod 0.0.1 settings' '[custom_server]' 'auth = mine.example.org' 'not a setting' > "$SETTINGS"
cp "$SETTINGS" "$DIR/with_mistake.ini"
UNTAGGED=1 run_again stdout1h.txt || true # it ends before the program starts
expect_not "update with a mistake: the default server is not used" "$DIR/stdout1h.txt" "bezgelor.com"
expect "update with a mistake: logged" "$DIR/wsmod.log" \
    "settings: wsmod\\settings.ini is from 0.0.1 and has a mistake, so it is not updated"
expect "update with a mistake: rejected, naming the line" "$DIR/wsmod.log" "settings: wsmod\\settings.ini rejected"
expect "update with a mistake: custom_server takes no server from it" "$DIR/wsmod.log" "custom_server: settings.ini is unusable, no server is taken from it"
if cmp -s "$SETTINGS" "$DIR/with_mistake.ini" && ! ls "$SETTINGS".*.bak > /dev/null 2>&1; then
    echo "ok   update with a mistake: the file left as it was, no backup"
else echo "FAIL update with a mistake: the file was changed or backed up"; fail=1; fi
# run 1h2: an older settings.ini that cannot be renamed (every name for a backup is taken) stays, and what it sets is used
# all the same: with settings that there are no more in it, as every file of 0.3.2 has, the game must still start
printf '%s\n' '# WSMod 0.0.1 settings' '[custom_server]' 'auth = mine.example.org' 'settings_key = WildStar' \
    'supply_arguments = yes' 'args =' '[ssao]' 'enabled = no' > "$SETTINGS"
cp "$SETTINGS" "$DIR/not_renamed.ini"
for n in "" .2 .3 .4 .5 .6 .7 .8 .9; do : > "$SETTINGS.0.0.1$n.bak"; done
UNTAGGED=1 run_again stdout1h2.txt || true # a fault ends it before the program starts
expect "update without a backup: the game starts, with the player's server" "$DIR/stdout1h2.txt" "argv1=mine.example.org"
expect "update without a backup: said"                   "$DIR/wsmod.log" "could not be kept as a backup, so it stays"
expect "update without a backup: the other settings too" "$DIR/wsmod.log" "feature: ssao disabled by settings.ini"
expect_not "update without a backup: no window"          "$DIR/wsmod.log" "dialog:"
if cmp -s "$SETTINGS" "$DIR/not_renamed.ini"; then echo "ok   update without a backup: the file is as it was"
else echo "FAIL update without a backup: the file was changed"; fail=1; fi
rm -f "$DIR"/wsmod/*.bak
cp "$DIR/with_mistake.ini" "$SETTINGS"

# run 1i: put right, it is updated and the server kept
sed -i '/^not a setting$/d' "$SETTINGS"
UNTAGGED=1 run_again stdout1i.txt
expect "update once put right: the player's server used" "$DIR/stdout1i.txt" "argv1=mine.example.org"
expect "update once put right: the new file says its version" "$SETTINGS" "# WSMod $VERSION settings"
rm -f "$DIR"/wsmod/*.bak

# runs 1i2 and 1i3: a log that has grown large is put away, in place of the one put away before; a small one goes on
echo "older" > "$DIR/wsmod.old.log"
head -c 5300000 /dev/zero | tr '\0' 'x' > "$DIR/wsmod.log"
(cd "$DIR" && wine probe.exe > /dev/null)
if [ "$(wc -c < "$DIR/wsmod.old.log")" -eq 5300000 ]; then echo "ok   log: a large one is put away"
else echo "FAIL log: a large one is not wsmod.old.log"; fail=1; fi
if head -1 "$DIR/wsmod.log" | grep -qF "log: the one before had grown large and is wsmod.old.log now"; then echo "ok   log: a new one is begun, and says so"
else echo "FAIL log: no new one that says so"; fail=1; fi
(cd "$DIR" && wine probe.exe > /dev/null)
if [ "$(grep -c "proxy attached" "$DIR/wsmod.log")" -eq 2 ] && [ "$(wc -c < "$DIR/wsmod.old.log")" -eq 5300000 ]; then
    echo "ok   log: a small one goes on"
else echo "FAIL log: a small one was put away, or lost"; fail=1; fi
rm -f "$DIR/wsmod.old.log"

# run 1j: a password and a token on the command line reach the game but not the log
rm -f "$SETTINGS"
run_again stdout1j.txt /password hunter2 /authtoken "tok en" /lang fr
expect "secrets: the game gets them"                  "$DIR/stdout1j.txt" "/password hunter2 /authtoken"
expect_not "secrets: the password is not logged"      "$DIR/wsmod.log" "hunter2"
expect_not "secrets: the token is not logged"         "$DIR/wsmod.log" "tok en"
if [ "$(grep -c '/password \*\*\* /authtoken \*\*\* /lang fr' "$DIR/wsmod.log")" -eq 2 ]; then
    echo "ok   secrets: hidden in both lines that show the command line"
else echo "FAIL secrets: both command lines should show *** for each"; fail=1; fi

# --- the Custom Server feature -------------------------------------------------------------------------
# run 2: the user edits the file to their own server; the existing file must not be overwritten
printf '%s\n' '[custom_server]' 'auth = test.example.org' 'language = en' > "$SETTINGS"
run_again stdout2.txt
expect "edited: argv[0] is /auth"                     "$DIR/stdout2.txt" "argv0=/auth"
expect "edited: argv[1] is the custom server"         "$DIR/stdout2.txt" "argv1=test.example.org"
expect "edited: the addresses follow the server"      "$DIR/wsmod.log"   "custom_server: the server is test.example.org; banners from http://test.example.org/banners/"
expect "edited: file was kept, not recreated"         "$SETTINGS" "test.example.org"
expect_not "edited: file not recreated (log)"         "$DIR/wsmod.log"   "settings: created wsmod\\settings.ini"

# run 2 (language): only the French files are installed: the game is started in French, whatever asks for another one
PATCH_DIR="$(dirname "$DIR")/Patch"
expect "no language installed: told in the log"       "$DIR/wsmod.log"   "custom_server: no language's files (ClientDataEN, DE, or FR) are in the game's Patch folder"
[ ! -e "$PATCH_DIR/ClientData.index" ] || { echo "$PATCH_DIR is a real game's: use another WORKDIR" >&2; exit 2; }
rm -rf "$PATCH_DIR"; mkdir "$PATCH_DIR"
touch "$PATCH_DIR/ClientDataFR.index" "$PATCH_DIR/ClientDataFR.archive" "$PATCH_DIR/ClientDataEN.index" # no EN archive
run_again stdout2l.txt
expect "only French installed: the game gets /lang fr" "$DIR/stdout2l.txt" "/authNc test.example.org /lang fr /patcher"
expect "only French installed: told in the log"       "$DIR/wsmod.log"   "so the game starts with /lang fr"
touch "$PATCH_DIR/ClientDataEN.archive"
run_again stdout2m.txt
expect "both installed: the language asked for stays" "$DIR/stdout2m.txt" "/authNc test.example.org /lang en /patcher"
expect_not "both installed: nothing in the log"       "$DIR/wsmod.log"   "custom_server: the files of the language"
rm -rf "$PATCH_DIR"

# run 2a: a file saved with a UTF-8 byte order mark (Notepad's "UTF-8 with BOM") is read like any other
{ printf '\xef\xbb\xbf'; printf '%s\n' '# saved by Notepad' '[custom_server]' 'auth = bom.example.org'; } > "$SETTINGS"
run_again stdout2a.txt
expect "byte order mark: the file is used"            "$DIR/stdout2a.txt" "argv1=bom.example.org"
expect_not "byte order mark: not rejected"            "$DIR/wsmod.log"    "rejected"

# run 2b: the six arguments are separate settings: the login, NCSoft login, and patcher servers can all differ
printf '%s\n' '[custom_server]' 'auth = a.example' 'auth_nc = b.example' 'patcher = c.example' 'settings_folder = Other' > "$SETTINGS"
run_again stdout2b.txt
expect "separate servers: the full argument list"     "$DIR/stdout2b.txt" "args=/auth a.example /authNc b.example /lang en /patcher c.example /SettingsKey Other /realmDataCenterId 9"

# run 3: custom_args -> it counts before the other keys, which fill in the rest; the addresses go by the server it names
printf '%s\n' '[custom_server]' 'custom_args = /lang de /auth c.example /NoSound' 'auth = a.example' 'crash_reports = none' > "$SETTINGS"
run_again stdout3.txt
expect "custom_args: all the game needs"              "$DIR/stdout3.txt" "args=/auth c.example /authNc c.example /patcher c.example /SettingsKey WildStar /realmDataCenterId 9 /lang de /NoSound"
expect "custom_args: the addresses go by its server"  "$DIR/wsmod.log"   "custom_server: the server is c.example; banners from http://c.example/banners/, crash reports to nowhere"

# run 4: a bad value is refused and must not silently pick a server
printf '%s\n' '[custom_server]' 'auth = bad host' > "$SETTINGS"
run_again stdout4.txt || true # it ends before the program starts
expect_not "bad value: nothing supplied" "$DIR/stdout4.txt" "bezgelor.com"
expect "bad value: rejected in the log, with the line" "$DIR/wsmod.log"  "custom_server: [custom_server] rejected, no server is taken from it (line 3:"
expect "bad value: the player is told, with the line"  "$DIR/wsmod.log"  "dialog: There is a mistake in wsmod\\settings.ini"
expect "bad value: what is wrong is in it"            "$DIR/wsmod.log"  "line 3: bad auth"
expect "bad value: the game does not start"           "$DIR/wsmod.log"  "process: ended before the game starts"
expect_not "bad value: none of the program ran"       "$DIR/stdout4.txt" "argv0"
run_again stdout4a.txt /auth own.example.org
expect "bad value, but an /auth of the player's own: it is used" "$DIR/stdout4a.txt" "argv1=own.example.org"
expect "bad value, but an /auth of the player's own: the rest is the defaults'" "$DIR/stdout4a.txt" "args=/auth own.example.org /authNc own.example.org /patcher own.example.org /lang en /SettingsKey WildStar /realmDataCenterId 9"
expect "bad value, but an /auth of the player's own: no reports are sent" "$DIR/wsmod.log" "banners from http://own.example.org/banners/, crash reports to nowhere"
expect_not "bad value, but an /auth of the player's own: no window" "$DIR/wsmod.log" "dialog:"

# run 4a2: a bad value of its debugging key in diagnostics.ini is told in the log, and the game starts all the same
printf '%s\n' '[custom_server]' 'auth = test.example.org' > "$SETTINGS"
printf '%s\n' '[custom_server]' 'debug_dump_errors = on' > "$DIAGNOSTICS"
KEEP_DIAGNOSTICS=1 run_again stdout4a2.txt
expect "bad debugging key: the server is used"        "$DIR/stdout4a2.txt" "argv1=test.example.org"
expect "bad debugging key: told in the log, with its file and line" "$DIR/wsmod.log" "custom_server: a debugging key is left at its default (diagnostics.ini line 3: debug_dump_errors: expected yes or no: on)"
expect_not "bad debugging key: no window"             "$DIR/wsmod.log"   "dialog:"

# run 4b: a typo in a key name of this feature is refused too
printf '%s\n' '[custom_server]' 'sever = test.example.org' > "$SETTINGS"
run_again stdout4b.txt || true # it ends before the program starts
expect_not "typo in key: nothing supplied" "$DIR/stdout4b.txt" "bezgelor.com"
expect "typo in key: rejected, naming the key"        "$DIR/wsmod.log"   "unknown key: sever"

# run 4c: the whole file has a syntax error (a setting outside any section): every feature is told the settings are
# unusable; custom_server then supplies nothing, and the other features are still set up (stack_dump from
# diagnostics.ini)
printf '%s\n' 'auth = test.example.org' > "$SETTINGS"
run_again stdout4c.txt || true # it ends before the program starts
expect_not "syntax error: nothing supplied" "$DIR/stdout4c.txt" "bezgelor.com"
expect "syntax error: file rejected, naming the line" "$DIR/wsmod.log"   "settings: wsmod\\settings.ini rejected"
expect "syntax error: custom_server says why it did nothing" "$DIR/wsmod.log" "custom_server: settings.ini is unusable, no server is taken from it"
expect "syntax error: the player is told"              "$DIR/wsmod.log"  "dialog: There is a mistake in wsmod\\settings.ini"
run_again stdout4c2.txt /auth own.example.org
expect "syntax error, but an /auth of the player's own: it is used" "$DIR/stdout4c2.txt" "argv1=own.example.org"
expect "syntax error: other features unaffected (still off by default)" "$DIR/wsmod.log" "feature: stack_dump disabled by diagnostics.ini"

# run 4d: the settings file is a directory -> unreadable but present: refused, not replaced by defaults
rm -f "$SETTINGS"; mkdir "$SETTINGS"
run_again stdout4d.txt || true # it ends before the program starts
expect_not "unreadable file: nothing supplied" "$DIR/stdout4d.txt" "bezgelor.com"
expect "unreadable file: logged"                      "$DIR/wsmod.log"   "settings: cannot read wsmod\\settings.ini"
expect "unreadable file: the player is told"           "$DIR/wsmod.log"  "dialog: There is a mistake"
rmdir "$SETTINGS"

# --- every feature has `enabled`, handled by the core --------------------------------------------------------
# run 4e: enabled = no switches the whole feature off: custom_server supplies nothing and logs nothing; meanwhile
# stack_dump, which is off by default, is switched on
printf '%s\n' '[custom_server]' 'enabled = no' '[stack_dump]' 'enabled = yes' > "$SETTINGS"
run_again stdout4e.txt
expect "enabled = no: logged by the core"             "$DIR/wsmod.log"   "feature: custom_server disabled by settings.ini"
expect_not "enabled = no: nothing supplied"        "$DIR/stdout4e.txt" "bezgelor.com"
expect_not "enabled = no: no server lines at all"     "$DIR/wsmod.log"   "custom_server:"
expect "enabled = yes: stack_dump, off by default, runs" "$DIR/wsmod.log"   "stack_dump: watching for"

# run 4e2: args_fixer alone (custom_server off): the program name goes, the caller's arguments are untouched
printf '%s\n' '[custom_server]' 'enabled = no' > "$SETTINGS"
run_again stdout4e2.txt /lang fr
expect "args_fixer alone: the first argument is argv[0]" "$DIR/stdout4e2.txt" "argv0=/lang"
expect "args_fixer alone: the line logged"            "$DIR/wsmod.log"   "command line: the game will see: /lang fr"

# run 4e3: args_fixer off and nothing supplied: the game is shown the real command line, program name first
printf '%s\n' '[args_fixer]' 'enabled = no' '[custom_server]' 'enabled = no' > "$SETTINGS"
run_again stdout4e3.txt /lang fr
expect "args_fixer disabled: logged by the core"     "$DIR/wsmod.log"   "feature: args_fixer disabled by settings.ini"
expect "args_fixer disabled: the program name stays argv[0]" "$DIR/stdout4e3.txt" "argv0=Z:"
expect_not "args_fixer disabled: no command line override" "$DIR/wsmod.log" "command line: the game will see"

# run 4f: another feature switched off; custom_server (no section of its own) uses the defaults
printf '%s\n' '[foliage]' 'enabled = no' '[stack_dump]' 'enabled = false' > "$SETTINGS"
run_again stdout4f.txt
expect "foliage off: logged"                         "$DIR/wsmod.log"   "feature: foliage disabled by settings.ini"
expect "stack_dump off: logged"                       "$DIR/wsmod.log"   "feature: stack_dump disabled by diagnostics.ini"
expect "missing [custom_server]: the defaults apply"  "$DIR/stdout4f.txt" "argv1=bezgelor.com"
expect_not "disabled: foliage did nothing"            "$DIR/wsmod.log"   "foliage:"
expect_not "disabled: no stack_dump watcher"          "$DIR/wsmod.log"   "stack_dump: watching"

# run 4f2: the off-by-default features switched on
printf '%s\n' '[stack_dump]' 'enabled = yes' '[event_tracer]' 'enabled = yes' '[sender_tracer]' 'enabled = yes' '[message_injector]' 'enabled = yes' '[packet_log]' 'enabled = yes' '[frame_probe]' 'enabled = yes' 'frames = 2' '[light_probe]' 'enabled = yes' '[time_of_day]' 'enabled = yes' '[distance_render]' 'enabled = yes' '[lod]' 'enabled = yes' '[ssao]' 'enabled = yes' '[shadows]' 'enabled = yes' '[terrain_detail]' 'enabled = yes' '[foliage]' 'enabled = yes' '[lighting]' 'enabled = yes' '[godrays]' 'enabled = yes' '[skybox]' 'enabled = yes' '[cmaa2]' 'enabled = yes' '[asset_names]' 'enabled = yes' '[steady_wind]' 'enabled = yes' '[addon_sizes]' 'enabled = yes' '[item_icons]' 'enabled = yes' '[autoloot]' 'enabled = yes' '[parallel_draws]' 'enabled = yes' '[pose_cull]' 'enabled = yes' '[occlusion_cull]' 'enabled = yes' '[job_signals]' 'enabled = yes' '[texture_jobs]' 'enabled = yes' '[script_checks]' 'enabled = yes' '[bone_matrices]' 'enabled = yes' '[sky_reflections]' 'enabled = yes' > "$SETTINGS"
run_again stdout4f2.txt
expect "enabled = yes: stack_dump runs"               "$DIR/wsmod.log"   "stack_dump: watching for"
expect_not "enabled = yes: nothing reported as off"   "$DIR/wsmod.log"   "off by default"
expect "enabled = yes, no id: message_injector does nothing" "$DIR/wsmod.log" "message_injector: set id to a message number (1 to 0xffff) to use it, nothing hooked"
expect "enabled = yes: the shared hooks hooked D3D11CreateDevice" "$DIR/wsmod.log" "hook: D3D11CreateDevice"
expect "enabled = yes: the shared hooks refuse a different build's frames" "$DIR/wsmod.log" "d3d11: the code that shows a frame is not the build this knows; no feature is told about frames"
expect "enabled = yes: frame_probe watches for its file"  "$DIR/wsmod.log" "capture_frame to log the next 2 frame(s)"
expect_not "enabled = yes: frame_probe and the graphics features share the hooks" "$DIR/wsmod.log" "could not hook D3D11CreateDevice"
expect "enabled = yes: light_probe refuses a different build" "$DIR/wsmod.log" "light_probe: the scene's code is not the build this knows, nothing watched"
expect "enabled = yes: time_of_day refuses a different build" "$DIR/wsmod.log" "time_of_day: the world's clock is not the build this knows, nothing changed"
expect "enabled = yes: patch_times refuses a different build" "$DIR/wsmod.log" "patch_times: the code that checks the patch files is not the build this knows, nothing changed"
expect "enabled = yes: asset_names refuses a different build" "$DIR/wsmod.log" "asset_names: the code that opens files is not the build this knows, nothing changed"
expect "enabled = yes: sky_seams refuses a different build" "$DIR/wsmod.log" "sky_seams: the code that makes textures is not the build this knows, nothing changed"
expect "enabled = yes: steady_wind refuses a different build" "$DIR/wsmod.log" "steady_wind: the wind's code is not the build this knows, nothing changed"
expect "enabled = yes: addon_sizes refuses a different build" "$DIR/wsmod.log" "addon_sizes: the code that measures addons is not the build this knows, nothing changed"
expect "enabled = yes: item_icons refuses a different build" "$DIR/wsmod.log" "item_icons: the code that gives items their icons is not the build this knows, nothing changed"
expect "enabled = yes: wide_map refuses a different build" "$DIR/wsmod.log" "wide_map: the code that places the map is not the build this knows, nothing changed"
expect "enabled = yes: map_zoom refuses a different build" "$DIR/wsmod.log" "map_zoom: the zone map's code is not the build this knows, nothing changed"
expect "enabled = yes: autoloot refuses a different build" "$DIR/wsmod.log" "autoloot: the code that takes loot is not the build this knows, nothing changed"
expect "enabled = yes: godrays refuses a different build" "$DIR/wsmod.log" "godrays: the scene's code is not the build this knows, nothing changed"
expect "enabled = yes: distance_render refuses a different build" "$DIR/wsmod.log" "distance_render: the scene's code is not the build this knows, nothing changed"
expect "enabled = yes: lod refuses a different build" "$DIR/wsmod.log" "lod: the code that reads the game's files is not the build this knows: there are no stand-ins"
expect "enabled = yes: skybox refuses a different build" "$DIR/wsmod.log" "skybox: the sky's code is not the build this knows, nothing changed"
expect "enabled = yes: lighting refuses a different build" "$DIR/wsmod.log" "lighting: the renderer's target code is not the build this knows, nothing changed"
expect "enabled = yes: foliage refuses a different build" "$DIR/wsmod.log" "foliage: the plants' code is not the build this knows, nothing changed"
expect "enabled = yes: parallel_draws refuses a different build" "$DIR/wsmod.log" "parallel_draws: the renderer's code is not the build this knows, nothing changed"
expect "enabled = yes: pose_cull refuses a different build" "$DIR/wsmod.log" "pose_cull: the character update's code is not the build this knows"
expect "enabled = yes: occlusion_cull refuses a different build" "$DIR/wsmod.log" "occlusion_cull: the scene's code is not the build this knows, nothing changed"
expect "enabled = yes: job_workers' sorts refuse a different build" "$DIR/wsmod.log" "job_workers: the sorts of the land's squares are not the build this knows, they are left alone"
expect "enabled = yes: script_checks refuses a different build" "$DIR/wsmod.log" "script_checks: the code that starts the scripts is not the build this knows, nothing changed"
expect "enabled = yes: bone_matrices refuses a different build" "$DIR/wsmod.log" "bone_matrices: the bones' code is not the build this knows, nothing changed"
expect "enabled = yes: sky_reflections refuses a different build" "$DIR/wsmod.log" "sky_reflections: the reflected sky's code is not the build this knows, nothing changed"
expect "enabled = yes: job_workers' object update refuses a different build" "$DIR/wsmod.log" "job_workers: the object update's code is not the build this knows, its levels are left alone"
expect "enabled = yes: job_workers' job wait refuses a different build" "$DIR/wsmod.log" "job_workers: the job wait's code is not the build this knows; the main thread waits as before"
expect "enabled = yes: job_workers' worker count refuses a different build" "$DIR/wsmod.log" "job_workers: the job system's code is not the build this knows; it starts its usual worker threads"
expect "enabled = yes: job_signals refuses a different build" "$DIR/wsmod.log" "job_signals: the game's event code is not the build this knows, nothing changed"
expect "enabled = yes: texture_jobs refuses a different build" "$DIR/wsmod.log" "texture_jobs: the game's job code is not the build this knows, nothing changed"

# run 4f2b: event_tracer, sender_tracer, message_injector, and packet_log switched on in a program that is
# not the game: the functions they watch are not there, so each refuses and hooks nothing
printf '%s\n' '[event_tracer]' 'enabled = yes' 'messages_only = yes' '[sender_tracer]' 'enabled = yes' 'stack = yes' '[message_injector]' 'enabled = yes' 'id = 0xc7' '[packet_log]' 'enabled = yes' > "$SETTINGS"
run_again stdout4f2b.txt
expect "enabled = yes: event_tracer refuses a different build" "$DIR/wsmod.log" "event_tracer: the event firer is not where this build expects, nothing hooked"
expect "enabled = yes: sender_tracer refuses a different build" "$DIR/wsmod.log" "sender_tracer: a sender is not where this build expects, nothing hooked"
expect_not "refused: event_tracer logs no link"       "$DIR/wsmod.log"   "event_tracer: logging"
expect_not "refused: sender_tracer logs no link"      "$DIR/wsmod.log"   "sender_tracer: logging"
expect "enabled = yes: message_injector refuses a different build" "$DIR/wsmod.log" "game/messages: the message handler is not where this build expects, nothing hooked"
expect "enabled = yes: packet_log refuses a different build" "$DIR/wsmod.log" "packet_log: the cipher is not where this build expects, nothing hooked"
expect_not "refused: packet_log hooks nothing"        "$DIR/wsmod.log"   "packet_log: logging"
expect_not "refused: message_injector watches nothing" "$DIR/wsmod.log"  "message_injector: watching"

# run 4f2c: a bad value in each of those four sections is rejected with its diagnostics.ini line, and nothing is hooked
printf '%s\n' '[event_tracer]' 'enabled = yes' 'log_messages = maybe' '[sender_tracer]' 'enabled = yes' 'stack = 2' '[message_injector]' 'enabled = yes' 'id = 0xc7' 'patch = 0x10=zz' '[packet_log]' 'enabled = yes' 'skip = 0x10000' > "$SETTINGS"
run_again stdout4f2c.txt
expect "bad log_messages: rejected, with the line"    "$DIR/wsmod.log"   "event_tracer: [event_tracer] rejected, nothing changed (diagnostics.ini line 26: log_messages: expected yes or no: maybe)"
expect "bad patch: rejected, with the line"           "$DIR/wsmod.log"   "message_injector: [message_injector] rejected, nothing changed (diagnostics.ini line 77: patch: bytes must be 1 to 16 whole bytes of hex digits: 0x10=zz)"
expect_not "bad patch: nothing watched"               "$DIR/wsmod.log"   "message_injector: watching"
expect "bad skip: rejected, with the line"            "$DIR/wsmod.log"   "packet_log: [packet_log] rejected, nothing changed (diagnostics.ini line 58: skip: not a message number from 0 to 0xffff: 0x10000)"
expect "bad stack: rejected, with the line"           "$DIR/wsmod.log"   "sender_tracer: [sender_tracer] rejected, nothing changed (diagnostics.ini line 35: stack: expected yes or no: 2)"

# run 4f3: a value out of its range is rejected with its file, line, and range
printf '%s\n' '[ssao]' 'enabled = yes' 'strength = 500' > "$SETTINGS"
run_again stdout4f3.txt
expect "bad strength: rejected, with the line and range" "$DIR/wsmod.log" "ssao: [ssao] rejected, nothing changed (settings.ini line 4: strength: expected a number from 0 to 400: 500)"

# run 4g: a bad value for `enabled` stops that feature, and says why
printf '%s\n' '[stack_dump]' 'enabled = maybe' > "$SETTINGS"
run_again stdout4g.txt
expect "bad enabled: feature skipped, with the reason" "$DIR/wsmod.log"  "feature: stack_dump skipped, diagnostics.ini line 18: enabled: expected yes or no: maybe"

# run 4h: typos are warned about, not fatal
printf '%s\n' '[stack_dump]' 'enabled = yes' 'enabeld = no' '[no_such_feature]' 'x = 1' > "$SETTINGS"
run_again stdout4h.txt
expect "typo in a key: warned about"                  "$DIR/wsmod.log"   "settings: settings.ini [stack_dump] line 4: unknown key 'enabeld', ignored"
expect "unknown section: warned about"                "$DIR/wsmod.log"   "settings: settings.ini line 6: unknown section [no_such_feature], ignored"
expect "typos: the feature still ran"                 "$DIR/wsmod.log"   "stack_dump: watching for"
expect "typos: custom_server unaffected"              "$DIR/stdout4h.txt" "argv1=bezgelor.com"

# --- normal command-line arguments work, and settings.ini only fills in what is missing ------------
cp "$DEFAULT_INI" "$SETTINGS"      # the default file (Bezgelor) for the next runs

# run 5: a server given normally (program name first) -> it is used, and settings.ini fills in only what is not a server
run_again stdout5.txt /auth custom.example.org /authNc custom.example.org
expect "args given: argv[0] is /auth"                "$DIR/stdout5.txt" "argv0=/auth"
expect "args given: their server is used"            "$DIR/stdout5.txt" "argv1=custom.example.org"
if grep -qF "bezgelor.com" "$DIR/stdout5.txt"; then echo "FAIL args given but the server of settings.ini was mixed in"; fail=1; else echo "ok   args given: the server of settings.ini not mixed in"; fi

# run 5b: a server alone, and not first -> it is first, and nothing the game needs is missing
run_again stdout5b.txt /lang fr /auth custom.example.org
expect "a server alone: all the game needs"          "$DIR/stdout5b.txt" "args=/auth custom.example.org /authNc custom.example.org /patcher custom.example.org /SettingsKey WildStar /realmDataCenterId 9 /lang fr"

# run 6: only an unrelated argument -> settings.ini supplies the server, the argument takes the place of its own
run_again stdout6.txt /lang fr
expect "extra arg: settings.ini supplies /auth"      "$DIR/stdout6.txt" "argv0=/auth"
expect "extra arg: Bezgelor from settings.ini"       "$DIR/stdout6.txt" "argv1=bezgelor.com"
expect "extra arg: the caller's argument is kept"    "$DIR/stdout6.txt" "/lang fr"
expect_not "extra arg: and not after the settings' own, which the game would take" "$DIR/stdout6.txt" "/lang en"

# runs 6b to 6c: ssao and shadows hook the device (once when both are on) and report their settings; each setting is
# read, a removed setting is warned about as an unknown key and not read, and a value out of range is rejected
printf '%s\n' '[ssao]' 'enabled = yes' 'strength = 150' > "$SETTINGS"
run_again stdout6b.txt
expect "ssao: hooked D3D11CreateDevice"              "$DIR/wsmod.log" "hook: D3D11CreateDevice"
expect "ssao: reports its settings"                  "$DIR/wsmod.log" "ssao: ASSAO, strength 150%, radius 60 cm to 300 m, 20% on direct light"
printf '%s\n' '[ssao]' 'enabled = yes' 'debug_log_cost = yes' 'half_resolution = yes' > "$SETTINGS"
run_again stdout6d.txt
expect "ssao: debug_log_cost is read" "$DIR/wsmod.log" "ssao: ASSAO, strength 250%, radius 60 cm to 300 m, 20% on direct light, debug_log_cost"
expect "ssao: the removed half_resolution is reported, not fatal" "$DIR/wsmod.log" "[ssao] line 5: unknown key 'half_resolution', ignored"
printf '%s\n' '[ssao]' 'enabled = yes' '[shadows]' 'enabled = yes' 'debug_log_cost = yes' > "$SETTINGS"
run_again stdout6h.txt
expect "ssao and shadows: ssao is on beside shadows" "$DIR/wsmod.log" "ssao: ASSAO, strength 250%, radius 60 cm to 300 m, 20% on direct light"
expect "ssao and shadows: shadows is on beside ssao" "$DIR/wsmod.log" "shadows: to 70 m, 10% dark, debug_log_cost"
expect "ssao and shadows: D3D11CreateDevice is hooked" "$DIR/wsmod.log" "hook: D3D11CreateDevice"
if [ "$(grep -c 'hook: D3D11CreateDevice' "$DIR/wsmod.log")" = 1 ]; then echo "ok   ssao and shadows: D3D11CreateDevice is hooked once"; else echo "FAIL ssao and shadows: D3D11CreateDevice is hooked once"; fail=1; fi
printf '%s\n' '[shadows]' 'enabled = yes' 'refit = no' 'shadow_darkness_percent = 45' 'shadow_distance_m = 60' > "$SETTINGS"
run_again stdout6i.txt
expect "shadows: shadow_distance_m is read, the removed shadow_darkness_percent not" "$DIR/wsmod.log" "shadows: to 60 m, 10% dark"
expect "shadows: a removed setting is reported, not fatal" "$DIR/wsmod.log" "[shadows] line 4: unknown key 'refit', ignored"
printf '%s\n' '[shadows]' 'enabled = yes' 'map_size = 0' > "$SETTINGS"
run_again stdout6l.txt
expect "shadows: the removed map_size is reported, not fatal" "$DIR/wsmod.log" "[shadows] line 4: unknown key 'map_size', ignored"
printf '%s\n' '[shadows]' 'enabled = yes' 'debug_log_cost = yes' > "$SETTINGS"
run_again stdout6n.txt
expect "shadows: debug_log_cost is read" "$DIR/wsmod.log" "shadows: to 70 m, 10% dark, debug_log_cost"
printf '%s\n' '[shadows]' 'enabled = yes' 'shadow_distance_m = 91' > "$SETTINGS"
run_again stdout6m.txt
expect "shadows: a distance past 90 m is rejected"   "$DIR/wsmod.log" "shadows: [shadows] rejected, nothing changed"
expect_not "shadows: a rejected section changes nothing" "$DIR/wsmod.log" "shadows: to "
printf '%s\n' '[ssao]' 'enabled = yes' 'show_ao = yes' > "$SETTINGS"
run_again stdout6g.txt
expect "ssao: the old show_ao is reported, not fatal" "$DIR/wsmod.log" "[ssao] line 4: unknown key 'show_ao', ignored"
expect "ssao: the old show_ao does not turn the debug view on" "$DIR/wsmod.log" "ssao: ASSAO, strength 250%, radius 60 cm to 300 m, 20% on direct light"
printf '%s\n' '[ssao]' 'enabled = yes' 'strength = 120' 'direct_light_percent = 90' > "$SETTINGS"
run_again stdout6e.txt
expect "ssao: the strength is read, the removed direct_light_percent not" "$DIR/wsmod.log" "ssao: ASSAO, strength 120%, radius 60 cm to 300 m, 20% on direct light"
expect "ssao: the removed direct_light_percent is reported" "$DIR/wsmod.log" "[ssao] line 5: unknown key 'direct_light_percent', ignored"
printf '%s\n' '[ssao]' 'enabled = yes' 'radius_cm = 80' > "$SETTINGS"
run_again stdout6e.txt
expect "ssao: the removed radius_cm is reported, not read" "$DIR/wsmod.log" "[ssao] line 4: unknown key 'radius_cm', ignored"
printf '%s\n' '[ssao]' 'enabled = yes' 'detail_strength = 0' 'direct_light_percent = 50' > "$SETTINGS"
run_again stdout6f.txt
expect "ssao: the removed detail_strength is reported, not fatal" "$DIR/wsmod.log" "[ssao] line 4: unknown key 'detail_strength', ignored"
expect "ssao: with the removed detail_strength it still runs" "$DIR/wsmod.log" "ssao: ASSAO, strength 250%, radius 60 cm to 300 m, 20% on direct light"
printf '%s\n' '[ssao]' 'enabled = yes' 'strength = 401' > "$SETTINGS"
run_again stdout6c.txt
expect "ssao: a strength above 400% is rejected"      "$DIR/wsmod.log" "ssao: [ssao] rejected, nothing changed"

# run 7: an /auth on the command line comes before everything in the settings, custom_args too, and the addresses follow
printf '%s\n' '[custom_server]' 'custom_args = /auth not.this.example' > "$SETTINGS"
run_again stdout7.txt /auth custom.example.org /authNc custom.example.org
expect "an /auth of the player's own is used"          "$DIR/stdout7.txt" "argv1=custom.example.org"
expect "an /auth of the player's own: argv[0] is /auth" "$DIR/stdout7.txt" "argv0=/auth"
expect "an /auth of the player's own: the addresses follow" "$DIR/wsmod.log" "custom_server: the server is custom.example.org"

# --- DXVK's DLLs in wsmod/mods: never loaded as mods, and taken as DXVK's pair -------------------------------------
# Copies of the example mod stand in for DXVK's two DLLs: 64-bit DLLs, so the pair is ready, and with a WSModInit, so
# a mod loader that loaded them as mods would say they initialized. probe.exe is not WildStar, so dxvk_load stops at
# the game's call sites and loads nothing.
rm -f "$SETTINGS"
cp "$MOD_DLL" "$DIR/wsmod/mods/d3d11.dll"; cp "$MOD_DLL" "$DIR/wsmod/mods/DXGI.dll"
run_again stdout8a.txt
expect "mods: d3d11.dll is never loaded as a mod"         "$DIR/wsmod.log" "mods: 'd3d11.dll' is never loaded as a mod"
expect "mods: dxgi.dll is never loaded as a mod, in any case" "$DIR/wsmod.log" "mods: 'DXGI.dll' is never loaded as a mod"
expect_not "mods: d3d11.dll was not initialized as a mod"  "$DIR/wsmod.log" "mod 'd3d11.dll'"
expect_not "mods: dxgi.dll was not initialized as a mod"   "$DIR/wsmod.log" "mod 'DXGI.dll'"
expect "mods: the real mod still loads beside them"        "$DIR/wsmod.log" "mod 'example_trace_c.dll': initialized"
expect "mods: they are not counted as mods"                "$DIR/wsmod.log" "mods: 1 of 1 initialized"
expect "dxvk_load: wsmod/mods' pair is taken (then refused: not WildStar)" "$DIR/wsmod.log" "dxvk_load: the game's DirectX loading is not the build this knows"
expect_not "dxvk_load: nothing is said to be missing"      "$DIR/wsmod.log" "dxvk_load: only"
rm -f "$DIR/wsmod/mods/DXGI.dll"
run_again stdout8b.txt
expect "dxvk_load: one of the pair in wsmod/mods is not used" "$DIR/wsmod.log" "dxvk_load: only d3d11.dll is in wsmod\\mods, not DXVK's pair (d3d11.dll and dxgi.dll): it is not used"
expect_not "dxvk_load: one of the pair is not taken"       "$DIR/wsmod.log" "dxvk_load: the game's DirectX loading"
expect "mods: d3d11.dll alone is still never loaded as a mod" "$DIR/wsmod.log" "mods: 'd3d11.dll' is never loaded as a mod"
cp "$MOD_DLL" "$DIR/wsmod/mods/dxgi.dll"; cp "$MOD_DLL" "$DIR/d3d11.dll"; cp "$MOD_DLL" "$DIR/dxgi.dll"
run_again stdout8c.txt
expect "dxvk_load: with a pair in both, the game folder's is used" "$DIR/wsmod.log" "dxvk_load: wsmod\\mods holds DXVK's pair too; the pair in the game folder is used"
rm -f "$DIR/wsmod/mods/d3d11.dll" "$DIR/wsmod/mods/dxgi.dll" "$DIR/d3d11.dll" "$DIR/dxgi.dll"

# --- another tool's DirectX DLL in the game folder: the game loads the system's by full path, so that one is hooked --
# A copy of the example mod stands in for it again. It does not export the function, so a hook that finds the DLL by name
# fails.
printf '%s\n' '[ssao]' 'enabled = yes' > "$SETTINGS"
cp "$MOD_DLL" "$DIR/d3d11.dll"
run_again stdout9a.txt
tr 'A-Z' 'a-z' < "$DIR/wsmod.log" > "$DIR/log_lower.txt"
expect "a d3d11.dll in the game folder: the system's is hooked" "$DIR/log_lower.txt" 'hook: d3d11createdevice in c:\windows\system32\d3d11.dll'
rm -f "$DIR/d3d11.dll" "$SETTINGS"

if [ "$fail" -eq 0 ]; then
    echo "wine integration test passed"
else
    echo "--- wsmod.log"; cat "$DIR/wsmod.log"
    echo "--- stdout"; cat "$DIR"/stdout*.txt 2>/dev/null
    exit 1
fi
