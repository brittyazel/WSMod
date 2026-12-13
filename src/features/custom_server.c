// custom_server.c - applying the Custom Server setting
//
// Creates or reads wsmod/server.ini and has the game shown a rewritten command line (rules in
// cmdline_rewrite.h) so the client starts against the configured server; normal command-line
// arguments are made to work regardless.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "custom_server.h"

#include "../platform/encoding.h"
#include "../platform/files.h"
#include "../platform/log.h"
#include "../platform/process.h"
#include "cmdline_rewrite.h"
#include "server_config.h"

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define CONFIG_RELATIVE_PATH "wsmod\\server.ini"

constexpr int MAX_COMMAND_LINE = 2048; // Windows' own limit is 32767; the game's arguments are far shorter

static wchar_t g_rewritten[MAX_COMMAND_LINE]; // built once, so the pointer the game is given stays valid

/// Gets the text of server.ini: what is on disk, or (creating the file first) the defaults.
///
/// @param path  Full path of server.ini.
/// @return The text (the caller frees it with free()), or NULL = do nothing.
static char* load_or_create(const char* path) {
    char* text = wsmod_files_read_text(path);
    if (text) {
        return text;
    }

    if (wsmod_files_exists(path)) {
        wsmod_log("server: cannot read %s, command line left as is", CONFIG_RELATIVE_PATH);
        return nullptr;
    }

    const char* defaults = wsmod_server_config_default_text();
    if (wsmod_files_create_text(path, defaults)) {
        wsmod_log("server: created %s with the default server (%s)", CONFIG_RELATIVE_PATH, WSMOD_DEFAULT_SERVER);
    }
    else {
        wsmod_log("server: could not create %s, using the built-in defaults", CONFIG_RELATIVE_PATH);
    }

    char* copy = malloc(strlen(defaults) + 1);
    if (copy) {
        strcpy(copy, defaults);
    }
    return copy;
}

/// Reads the argument string to supply when the game is started without any, from server.ini (created
/// with the defaults if missing). Each failure case is logged.
///
/// @param wide_args   Receives the arguments as UTF-16.
/// @param wide_count  Room in `wide_args`, in characters, including the terminator.
/// @return False means "supply nothing": the file is unreadable, has a mistake, or says enabled = no.
static bool read_supplement_args(wchar_t* wide_args, size_t wide_count) {
    char path[WSMOD_MAX_PATH], error[256], args[WSMOD_MAX_ARGS];
    static WSModServerConfig config; // keep off the stack

    if (!wsmod_files_install_path(CONFIG_RELATIVE_PATH, path, sizeof path)) {
        return false;
    }

    // 1. get the file's text (creating the file on first start)
    char* text = load_or_create(path);
    if (!text) {
        return false;
    }

    bool parsed = wsmod_server_config_parse(text, &config, error, sizeof error);
    free(text);
    if (!parsed) {
        wsmod_log("server: %s rejected, nothing will be supplied (%s)", CONFIG_RELATIVE_PATH, error);
        return false;
    }

    // 2. the user can turn supplying off without deleting the file (it would be recreated)
    if (!config.enabled) {
        wsmod_log("server: supplying arguments disabled by enabled = no");
        return false;
    }

    // 3. build the argument string, and convert it to UTF-16 as the command-line hook wants
    if (!wsmod_server_config_args(&config, args, sizeof args)) {
        wsmod_log("server: arguments too long, nothing will be supplied");
        return false;
    }
    if (!wsmod_encoding_utf8_to_wide(args, wide_args, wide_count)) {
        wsmod_log("server: could not convert the arguments, nothing will be supplied");
        return false;
    }
    return true;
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
        wsmod_log("server: command line too long, left unchanged");
        return false;
    }

    // already what the game expects (e.g. started by an old starter script): nothing to override
    if (wcscmp(real, g_rewritten) == 0) {
        wsmod_log("server: command line already in the form the game expects, left as is");
        return true;
    }

    if (!wsmod_process_override_command_line(g_rewritten)) {
        return false;
    }

    wsmod_log("server: the game will see command line: %ls", g_rewritten);
    return true;
}

/// Makes the client start against a server. Two independent parts: normal command-line arguments
/// always work (a program name in front of /auth is dropped), and when none were given,
/// wsmod\server.ini (created with the Bezgelor defaults if missing) supplies them. An unreadable or
/// invalid file, or enabled = no, only switches off the supplying. Always logs what it did.
void wsmod_custom_server_apply() {
    wchar_t wide_args[WSMOD_MAX_ARGS];
    bool supplement = read_supplement_args(wide_args, WSMOD_MAX_ARGS);

    // the game starts either way; override_command_line logs its own success or failure
    (void)override_command_line(supplement ? wide_args : nullptr);
}
