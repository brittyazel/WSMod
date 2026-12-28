// custom_server.c - applying the Custom Server setting
//
// Reads the [custom_server] section of wsmod/settings.ini and does two things with it: adds a command-line step (rules
// in cmdline_supply.h) that supplies the arguments for the configured server when none were given, and gives the game
// the web addresses that are not on its command line (addresses, game_addresses). Removing the program name is the
// args_fixer feature's job, and must run before this one.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "custom_server.h"

#include "../../core/command_line.h"
#include "../../core/settings.h"
#include "../../platform/dialog.h"
#include "../../platform/encoding.h"
#include "../../platform/game/command_line.h"
#include "../../platform/log.h"
#include "../../platform/process.h"
#include "../../utils/cmdline.h"
#include "addresses.h"
#include "cmdline_supply.h"
#include "game_addresses.h"
#include "options.h"

#include <stdio.h>
#include <wchar.h>

static wchar_t g_wanted[WSMOD_CUSTOM_SERVER_MAX_ARGS]; // the arguments to supply, built once in apply

/// Tells the player that no server could be set, and why, and ends the game: without one it looks for its old launcher,
/// says that WildStar.exe could not be started, which helps nobody, and closes. Does nothing if the game was started
/// with an /auth of its own, which is all it needs.
///
/// @param problem  What is wrong.
static void tell_and_end(const char* problem) {
    if (wsmod_cmdline_find_switch(wsmod_process_command_line(), L"auth", nullptr, nullptr)) {
        return;
    }
    char text[640];
    (void)snprintf(text, sizeof text,
                   "There is a mistake in wsmod\\settings.ini, so the game does not know which server to join and "
                   "cannot start.\n\n%s\n\nPut it right, or delete the file: a new one is then made with the default "
                   "settings.",
                   problem);
    wsmod_dialog_show(text);
    wsmod_process_end();
}

/// Reads the settings, and the arguments to supply when the game is started without an /auth. Each failure is logged; a
/// mistake ends the game once the player was told of it (tell_and_end).
///
/// @param settings    The feature's section of settings.ini.
/// @param options     Receives the settings; the defaults if they cannot be used.
/// @param wide_args   Receives the arguments as UTF-16.
/// @param wide_count  Room in `wide_args`, in characters, including the terminator.
/// @return False means "supply nothing": the settings are unusable or have a mistake.
static bool read_settings(const WSModIniSection* settings, WSModCustomServerOptions* options, wchar_t* wide_args,
                          const size_t wide_count) {
    char error[320];
    char args[WSMOD_CUSTOM_SERVER_MAX_ARGS];

    // a settings file with a mistake is refused as a whole, so a typo never connects you to the wrong server
    if (!wsmod_ini_section_usable(settings)) {
        const char* problem = wsmod_settings_problem();
        wsmod_log("custom_server: settings.ini is unusable, nothing will be supplied");
        tell_and_end(problem ? problem : "the file cannot be used");
    }
    else if (!wsmod_custom_server_options_read(settings, options, error, sizeof error)) {
        wsmod_log("custom_server: [custom_server] rejected, nothing will be supplied (%s)", error);
        tell_and_end(error);
    }
    else if (!wsmod_custom_server_args(options, args, sizeof args) ||
        !wsmod_encoding_utf8_to_wide(args, wide_args, wide_count)) {
        wsmod_log("custom_server: arguments too long, nothing will be supplied");
        tell_and_end("[custom_server]: its settings are too long together");
    }
    else {
        return true;
    }
    static const WSModIniSection none = {.name = "custom_server"};
    (void)wsmod_custom_server_options_read(&none, options, error, sizeof error);
    return false;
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

/// Gives the game the web addresses, for the server that the command line it will see names.
///
/// @param options  The settings.
static void give_addresses(const WSModCustomServerOptions* options) {
    static wchar_t line[WSMOD_GAME_COMMAND_LINE_MAX];
    static WSModServerAddresses addresses;
    if (!wsmod_command_line_so_far(line, WSMOD_GAME_COMMAND_LINE_MAX)) {
        line[0] = L'\0'; // names none
    }
    wsmod_server_addresses(options, line, &addresses);
    wsmod_log("custom_server: the server is %s; banners from %s, crash reports to %s, the website is %s",
              addresses.auth[0] ? addresses.auth : "not named", addresses.banners[0] ? addresses.banners : "nowhere",
              addresses.crash_reports, addresses.website[0] ? addresses.website : "none");
    wsmod_game_addresses_give(&addresses);
}

/// Reads the [custom_server] section, adds the step that supplies the arguments, and gives the game its addresses. With
/// unusable or invalid settings the game starts as it was told if it was given an /auth, and does not start without
/// one; its addresses are then the defaults for that server, as the ones it came with make it hang.
///
/// @param settings  The [custom_server] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    static WSModCustomServerOptions options; // keep off the stack
    if (read_settings(settings, &options, g_wanted, WSMOD_CUSTOM_SERVER_MAX_ARGS) &&
        !wsmod_command_line_add_step(supply_step)) {
        wsmod_log("custom_server: too many command-line steps, nothing will be supplied");
    }
    give_addresses(&options);
}

/// The defaults it changed: before 0.3.3 the three servers were each written out. They are emptied, or auth alone would
/// not be enough to join another one.
static const WSModDefaultChange CHANGED_DEFAULTS[] = {
        {.version = "0.3.3", .key = "auth_nc", .value = WSMOD_CUSTOM_SERVER_DEFAULT_SERVER},
        {.version = "0.3.3", .key = "patcher", .value = WSMOD_CUSTOM_SERVER_DEFAULT_SERVER},
        {},
    };

const WSModFeature wsmod_custom_server_feature = {
        .name = "custom_server",
        .enabled_by_default = true,
        .description = WSMOD_CUSTOM_SERVER_DESCRIPTION,
        .default_settings = WSMOD_CUSTOM_SERVER_DEFAULT_SETTINGS,
        .keys = WSMOD_CUSTOM_SERVER_KEYS,
        .changed_defaults = CHANGED_DEFAULTS,
        .apply = apply,
    };
