// custom_server.c - applying the Custom Server setting
//
// Reads the [custom_server] section of wsmod/settings.ini and does two things with it: adds a command-line step (rules
// in cmdline_supply.h and language.h) that supplies the arguments the typed line lacks, for the configured server, in a
// language that is installed, and gives the game the web addresses that are not on its command line (addresses,
// game_addresses). Removing the program name is the
// args_fixer feature's job, and must run before this one.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "custom_server.h"

#include "../../core/command_line.h"
#include "../../core/settings.h"
#include "../../platform/dialog.h"
#include "../../platform/encoding.h"
#include "../../platform/files.h"
#include "../../platform/game/command_line.h"
#include "../../platform/log.h"
#include "../../platform/process.h"
#include "addresses.h"
#include "cmdline_supply.h"
#include "game_addresses.h"
#include "language.h"
#include "options.h"
#include "report_sender.h"
#include "request_limit.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

static WSModCustomServerOptions g_options; ///< The settings.
static wchar_t g_wanted[WSMOD_GAME_COMMAND_LINE_MAX]; ///< The arguments to supply.

/// Tells the player that no server could be set, and why, and ends the game: without one it looks for its old launcher,
/// says that WildStar.exe could not be started, which helps nobody, and closes. Does nothing if the game was started
/// with an /auth of its own, which is all it needs.
///
/// @param problem  What is wrong.
static void tell_and_end(const char* problem) {
    if (wsmod_cmdline_names_server(wsmod_process_command_line())) {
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

/// Reads the settings. A mistake is logged and ends the game once the player was told of it (tell_and_end), unless the
/// player typed a server: then the defaults are used, which never name another one, but no crash report is sent, as the
/// settings may have said so.
///
/// @param settings  The feature's section of settings.ini.
/// @param options   Receives the settings.
static void read_settings(const WSModIniSection* settings, WSModCustomServerOptions* options) {
    char error[320];

    // a settings file with a mistake is refused as a whole, so a typo never connects you to the wrong server
    if (!wsmod_ini_section_usable(settings)) {
        const char* problem = wsmod_settings_problem();
        wsmod_log("custom_server: settings.ini is unusable, no server is taken from it");
        tell_and_end(problem ? problem : "the file cannot be used");
    }
    else if (!wsmod_custom_server_options_read(settings, options, error, sizeof error)) {
        wsmod_log("custom_server: [custom_server] rejected, no server is taken from it (%s)", error);
        tell_and_end(error);
    }
    else {
        if (error[0] != '\0') {
            wsmod_log("custom_server: a debugging key is left at its default (%s)", error);
        }
        return;
    }
    static const WSModIniSection none = {.name = "custom_server"};
    (void)wsmod_custom_server_options_read(&none, options, error, sizeof error);
    strcpy(options->crash_reports, WSMOD_CUSTOM_SERVER_NONE);
}

/// Makes the arguments to supply: custom_args, and what it lacks from the other keys, by the rule for a typed line.
///
/// @param options  The settings.
/// @return False if they do not fit.
static bool make_wanted(const WSModCustomServerOptions* options) {
    char keys[WSMOD_CUSTOM_SERVER_MAX_ARGS];
    wchar_t wide_keys[WSMOD_CUSTOM_SERVER_MAX_ARGS];
    wchar_t wide_custom[WSMOD_CUSTOM_SERVER_MAX_ARGS];
    return wsmod_custom_server_args(options, keys, sizeof keys) &&
        wsmod_encoding_utf8_to_wide(keys, wide_keys, WSMOD_CUSTOM_SERVER_MAX_ARGS) &&
        wsmod_encoding_utf8_to_wide(options->custom_args, wide_custom, WSMOD_CUSTOM_SERVER_MAX_ARGS) &&
        wsmod_cmdline_supply(wide_custom, wide_keys, g_wanted, WSMOD_GAME_COMMAND_LINE_MAX);
}

/// Gives the game the web addresses, for the server that a command line names.
///
/// @param line  The line.
static void give_addresses(const wchar_t* line) {
    static WSModServerAddresses addresses;
    wsmod_server_addresses(&g_options, line, &addresses);
    wsmod_log("custom_server: the server is %s; banners from %s, crash reports to %s, the website is %s",
              addresses.auth[0] ? addresses.auth : "not named", addresses.banners[0] ? addresses.banners : "nowhere",
              addresses.crash_reports[0] ? addresses.crash_reports : "nowhere",
              addresses.website[0] ? addresses.website : "none");
    wsmod_game_addresses_give(&addresses);
    wsmod_report_sender_install(g_options.debug_dump_errors);
}

/// Tells whether a language's files are in the game's Patch folder. The game needs both of them.
///
/// @param language  One of WSMOD_LANGUAGES.
/// @return True if they are.
static bool language_installed(const char* language) {
    static const char* const ENDINGS[] = {"index", "archive"};
    for (size_t i = 0; i < sizeof ENDINGS / sizeof ENDINGS[0]; i++) {
        char relative[64];
        char path[WSMOD_MAX_PATH];
        (void)snprintf(relative, sizeof relative, "..\\Patch\\ClientData%s.%s", language, ENDINGS[i]);
        if (!wsmod_files_install_path(relative, path, sizeof path) || !wsmod_files_exists(path)) {
            return false;
        }
    }
    return true;
}

/// Has the line ask for a language that is installed, if the one it asks for is not. Logged when it does, and when
/// there is none at all, with which the game cannot start.
///
/// @param line   The line for the game; changed in place.
/// @param count  Room in it, in characters, including the terminator.
static void use_installed_language(wchar_t* line, const size_t count) {
    static wchar_t changed[WSMOD_GAME_COMMAND_LINE_MAX];
    bool installed[WSMOD_LANGUAGE_COUNT];
    bool any = false;
    for (size_t i = 0; i < WSMOD_LANGUAGE_COUNT; i++) {
        installed[i] = language_installed(WSMOD_LANGUAGES[i]);
        any = any || installed[i];
    }
    if (!any) {
        wsmod_log("custom_server: no language's files (ClientDataEN, DE, or FR) are in the game's Patch folder");
        return;
    }
    const char* language = wsmod_language_instead(line, installed);
    if (!language) {
        return;
    }
    if (!wsmod_language_set(line, language, changed, WSMOD_GAME_COMMAND_LINE_MAX) || wcslen(changed) >= count) {
        wsmod_log("custom_server: the files of the language asked for are not installed, and /lang %s does not fit",
                  language);
        return;
    }
    wcscpy(line, changed);
    wsmod_log("custom_server: the files of the language asked for are not installed, so the game starts with /lang %s, "
              "whose files are", language);
}

/// The command-line step: supplies the wanted arguments that a line lacks, sees to it that the language is installed, and
/// gives the game the web addresses for the server of the line this makes. It is the last step and runs once, so that is the line the game will see.
///
/// @param in         The line so far (the program name is already gone if args_fixer is on).
/// @param out        Receives the new line.
/// @param out_count  Room in `out`, in characters, including the terminator.
/// @return False if the result does not fit.
static bool supply_step(const wchar_t* in, wchar_t* out, const size_t out_count) {
    const bool fits = wsmod_cmdline_supply(in, g_wanted, out, out_count);
    if (fits) {
        use_installed_language(out, out_count);
    }
    give_addresses(fits ? out : in);
    return fits;
}

/// Reads the [custom_server] section and adds the step that does the rest. Each failure is logged.
///
/// @param settings  The [custom_server] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    wsmod_request_limit_install();
    read_settings(settings, &g_options);
    if (!make_wanted(&g_options)) {
        wsmod_log("custom_server: arguments too long, nothing will be supplied");
        tell_and_end("[custom_server]: its settings are too long together");
    }
    if (!wsmod_command_line_add_step(supply_step)) {
        wsmod_log("custom_server: too many command-line steps, nothing will be supplied");
    }
}

/// The defaults it changed: before 0.4.0 the three servers were each written out. They are emptied, or auth alone would
/// not be enough to join another one.
static const WSModDefaultChange CHANGED_DEFAULTS[] = {
        {.version = "0.4.0", .key = "auth_nc", .value = WSMOD_CUSTOM_SERVER_DEFAULT_SERVER},
        {.version = "0.4.0", .key = "patcher", .value = WSMOD_CUSTOM_SERVER_DEFAULT_SERVER},
        {},
    };

const WSModFeature wsmod_custom_server_feature = {
        .name = "custom_server",
        .enabled_by_default = true,
        .description = WSMOD_CUSTOM_SERVER_DESCRIPTION,
        .default_settings = WSMOD_CUSTOM_SERVER_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_CUSTOM_SERVER_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_CUSTOM_SERVER_KEYS,
        .changed_defaults = CHANGED_DEFAULTS,
        .apply = apply,
    };
