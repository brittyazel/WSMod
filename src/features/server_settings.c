// server_settings.c - applying the Custom Server setting
//
// Creates or reads wsmod/server.ini and hooks the command line so the client starts against the
// configured server; normal command-line arguments are made to work regardless.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "server_settings.h"

#include "cmdline_hook.h"
#include "../platform/encoding.h"
#include "../platform/files.h"
#include "../platform/log.h"
#include "server_config.h"

#include <stdlib.h>
#include <string.h>

#define CONFIG_RELATIVE_PATH "wsmod\\server.ini"

// The file's text: what is on disk, or (creating the file first) the defaults. NULL = do nothing.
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

// read_supplement_args: the argument string to supply when the game is started without any, read
// from server.ini (created with the defaults if missing). False means "supply nothing": the file is
// unreadable, has a mistake, or says enabled = no. Each case is logged.
static bool read_supplement_args(wchar_t* wide_args, size_t wide_count) {
    char path[WSMOD_MAX_PATH], error[256], args[WSMOD_MAX_ARGS];
    static WsmodServerConfig config; // keep off the stack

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

// wsmod_server_settings_apply: the whole Custom Server feature at startup, in two independent parts.
// (1) Normal arguments always work: "WildStar64.exe /auth host ..." has its program name dropped so
// the game accepts it. (2) When no arguments were given, server.ini supplies them (Bezgelor by
// default); that part is skipped if the file is disabled or invalid.
void wsmod_server_settings_apply() {
    wchar_t wide_args[WSMOD_MAX_ARGS];
    bool supplement = read_supplement_args(wide_args, WSMOD_MAX_ARGS);

    // the game starts either way; the hook logs its own success or failure
    (void)wsmod_cmdline_hook_install(supplement ? wide_args : nullptr);
}
