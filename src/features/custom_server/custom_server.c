// custom_server.c - applying the Custom Server setting
//
// Reads the [custom_server] section of wsmod/settings.ini and adds a command-line step (rules in
// cmdline_supply.h) that supplies the arguments for the configured server when none were given. Removing the
// program name is the args_fixer feature's job, and must run before this one.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "custom_server.h"

#include "../../core/command_line.h"
#include "../../platform/encoding.h"
#include "../../platform/log.h"
#include "cmdline_supply.h"
#include "options.h"

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static wchar_t g_wanted[WSMOD_CUSTOM_SERVER_MAX_ARGS]; // the arguments to supply, built once in apply

/// Reads the argument string to supply when the game is started without any, from the [custom_server] section.
/// Each failure case is logged.
///
/// @param settings    The feature's section of settings.ini.
/// @param wide_args   Receives the arguments as UTF-16.
/// @param wide_count  Room in `wide_args`, in characters, including the terminator.
/// @return False means "supply nothing": the settings are unusable, have a mistake, or say supply_arguments = no.
static bool read_supplement_args(const WSModIniSection* settings, wchar_t* wide_args, const size_t wide_count) {
    char error[256];
    char args[WSMOD_CUSTOM_SERVER_MAX_ARGS];
    static WSModCustomServerOptions config; // keep off the stack

    // 1. a settings file with a mistake is refused as a whole, so a typo never connects you to the wrong server
    if (!wsmod_ini_section_usable(settings)) {
        wsmod_log("custom_server: settings.ini is unusable, nothing will be supplied");
        return false;
    }
    if (!wsmod_custom_server_options_read(settings, &config, error, sizeof error)) {
        wsmod_log("custom_server: [custom_server] rejected, nothing will be supplied (%s)", error);
        return false;
    }

    // 2. the user can turn supplying off without turning the feature off
    if (!config.supply_arguments) {
        wsmod_log("custom_server: supplying arguments disabled by supply_arguments = no");
        return false;
    }

    // 3. build the argument string, and convert it to UTF-16 as the command-line hook wants
    if (!wsmod_custom_server_args(&config, args, sizeof args)) {
        wsmod_log("custom_server: arguments too long, nothing will be supplied");
        return false;
    }
    if (!wsmod_encoding_utf8_to_wide(args, wide_args, wide_count)) {
        wsmod_log("custom_server: could not convert the arguments, nothing will be supplied");
        return false;
    }
    return true;
}

/// The command-line step: supplies the wanted arguments to a line that has no /auth.
///
/// @param in         The line so far (the program name is already gone if args_fixer is on).
/// @param out        Receives the new line.
/// @param out_count  Room in `out`, in characters, including the terminator.
/// @return False if the result does not fit.
static bool supply_step(const wchar_t* in, wchar_t* out, const size_t out_count) {
    return wsmod_cmdline_supply(in, g_wanted, out, out_count);
}

/// Reads the [custom_server] section, builds the arguments, and adds the step that supplies them. Unusable or
/// invalid settings, or supply_arguments = no, mean nothing is supplied; the game still starts as it was told.
///
/// @param settings  The [custom_server] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    if (!read_supplement_args(settings, g_wanted, WSMOD_CUSTOM_SERVER_MAX_ARGS)) {
        return;
    }
    if (!wsmod_command_line_add_step(supply_step)) {
        wsmod_log("custom_server: too many command-line steps, nothing will be supplied");
    }
}

const WSModFeature wsmod_custom_server_feature = {
        .name = "custom_server",
        .enabled_by_default = true,
        .description = WSMOD_CUSTOM_SERVER_DESCRIPTION,
        .default_settings = WSMOD_CUSTOM_SERVER_DEFAULT_SETTINGS,
        .keys = WSMOD_CUSTOM_SERVER_KEYS,
        .apply = apply,
    };
