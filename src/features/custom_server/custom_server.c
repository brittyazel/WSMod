// custom_server.c - applying the Custom Server setting
//
// Reads the [custom_server] section of wsmod/settings.ini and has the game shown a rewritten command line (rules
// in cmdline_rewrite.h) so the client starts against the configured server; normal command-line
// arguments are made to work regardless.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "custom_server.h"

#include "../../platform/encoding.h"
#include "../../platform/game_image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/process.h"
#include "cmdline_rewrite.h"
#include "server_config.h"

#include <windows.h>

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static constexpr int MAX_COMMAND_LINE = 2048; // Windows' own limit is 32767; the game's arguments are far shorter

static wchar_t g_rewritten[MAX_COMMAND_LINE]; // built once, so the pointer the game is given stays valid

static LPWSTR (WINAPI *g_real_get_command_line)();

/// Reads the argument string to supply when the game is started without any, from the [custom_server] section.
/// Each failure case is logged.
///
/// @param settings    The feature's section of settings.ini.
/// @param wide_args   Receives the arguments as UTF-16.
/// @param wide_count  Room in `wide_args`, in characters, including the terminator.
/// @return False means "supply nothing": the settings are unusable, have a mistake, or say supply_arguments = no.
static bool read_supplement_args(const WSModIniSection* settings, wchar_t* wide_args, const size_t wide_count) {
    char error[256], args[WSMOD_MAX_ARGS];
    static WSModServerConfig config; // keep off the stack

    // 1. a settings file with a mistake is refused as a whole, so a typo never connects you to the wrong server
    if (!wsmod_ini_section_usable(settings)) {
        wsmod_log("custom_server: settings.ini is unusable, nothing will be supplied");
        return false;
    }
    if (!wsmod_server_config_from_section(settings, &config, error, sizeof error)) {
        wsmod_log("custom_server: [custom_server] rejected, nothing will be supplied (%s)", error);
        return false;
    }

    // 2. the user can turn supplying off without turning the feature off
    if (!config.supply_arguments) {
        wsmod_log("custom_server: supplying arguments disabled by supply_arguments = no");
        return false;
    }

    // 3. build the argument string, and convert it to UTF-16 as the command-line hook wants
    if (!wsmod_server_config_args(&config, args, sizeof args)) {
        wsmod_log("custom_server: arguments too long, nothing will be supplied");
        return false;
    }
    if (!wsmod_encoding_utf8_to_wide(args, wide_args, wide_count)) {
        wsmod_log("custom_server: could not convert the arguments, nothing will be supplied");
        return false;
    }
    return true;
}

/// Replacement for kernel32!GetCommandLineW. The return address tells us who is asking: the game gets
/// the rewritten line, every other caller still gets the real one.
///
/// @return The command line to report to this caller.
static LPWSTR WINAPI get_command_line_detour() {
    return wsmod_game_image_contains(__builtin_return_address(0)) ? g_rewritten : g_real_get_command_line();
}

/// Builds the rewritten line from the process's real command line and, only if it differs, has the game
/// shown it instead.
///
/// @param wanted_args  The arguments to supplement when none were given, or NULL to supplement nothing.
/// @return False, leaving the command line untouched, if the result does not fit or the override
///         cannot be installed.
static bool override_command_line(const wchar_t* wanted_args) {
    const wchar_t* real = wsmod_process_command_line();

    // build the new line now, from the real one, before anything is overridden
    if (!wsmod_cmdline_rewrite(real, wanted_args, g_rewritten, MAX_COMMAND_LINE)) {
        wsmod_log("custom_server: command line too long, left unchanged");
        return false;
    }

    // already what the game expects (e.g. started by an old starter script): nothing to override
    if (wcscmp(real, g_rewritten) == 0) {
        wsmod_log("custom_server: command line already in the form the game expects, left as is");
        return true;
    }

    if (!wsmod_hook_install_api(L"kernel32.dll", "GetCommandLineW", (void*)get_command_line_detour,
                                (void**)&g_real_get_command_line)) {
        return false;
    }

    wsmod_log("custom_server: the game will see command line: %ls", g_rewritten);
    return true;
}

/// Reads the [custom_server] section, builds the arguments, and has the game shown a rewritten command line;
/// normal command-line arguments are made to work regardless. Unusable or invalid settings, or
/// supply_arguments = no, only switch off the supplying.
///
/// @param settings  The [custom_server] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    wchar_t wide_args[WSMOD_MAX_ARGS];
    const bool supplement = read_supplement_args(settings, wide_args, WSMOD_MAX_ARGS);

    // the game starts either way; override_command_line logs its own success or failure
    (void)override_command_line(supplement ? wide_args : nullptr);
}

const WSModFeature wsmod_custom_server_feature = {
        .name = "custom_server",
        .enabled_by_default = true,
        .default_settings = WSMOD_SERVER_CONFIG_DEFAULT_SETTINGS,
        .keys = WSMOD_SERVER_CONFIG_KEYS,
        .apply = apply,
    };
