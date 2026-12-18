// settings.c - loading wsmod/settings.ini
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "settings.h"

#include "../platform/files.h"
#include "../platform/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SETTINGS_PATH "wsmod\\settings.ini"
static constexpr int MAX_FEATURES = 64;

static WSModIni g_ini;
static bool g_usable; // false: the file exists but could not be read or parsed

/// Builds the text of a new settings.ini: an explanation, then each group's banner and its features' [section]s
/// with their defaults.
///
/// @param groups  Every feature, in groups, in order.
/// @param count   How many groups.
/// @return The text (the caller frees it with free()), or nullptr if memory ran out.
static char* build_default_text(const WSModSettingsGroup* groups, const size_t count) {
    static constexpr char HEADER[] =
        "# WSMod settings\n"
        "#\n"
        "# One [section] per feature. Every feature starts with \"enabled = yes\" or \"enabled = no\"; change it to\n"
        "# switch the feature on or off. A line starting with # is a comment. The loader creates this file the\n"
        "# first time the game starts and never overwrites it; a feature that is missing from it uses its\n"
        "# defaults. Delete the file to get a fresh one.\n";

    size_t size = sizeof HEADER;
    for (size_t g = 0; g < count; g++) {
        size += 2 + strlen(groups[g].banner);
        for (size_t i = 0; i < groups[g].count; i++) {
            const WSModFeature* f = groups[g].features[i];
            size += strlen(f->name) + 4 + sizeof "enabled = false\n" + (f->description ? strlen(f->description) : 0) +
                (f->default_settings ? strlen(f->default_settings) : 0);
        }
    }
    char* text = malloc(size);
    if (!text) {
        return nullptr;
    }
    size_t used = (size_t)snprintf(text, size, "%s", HEADER);
    for (size_t g = 0; g < count; g++) {
        used += (size_t)snprintf(text + used, size - used, "\n%s", groups[g].banner);
        for (size_t i = 0; i < groups[g].count; i++) {
            const WSModFeature* f = groups[g].features[i];
            used += (size_t)snprintf(text + used, size - used, "\n%s[%s]\nenabled = %s\n%s",
                                     f->description ? f->description : "", f->name,
                                     f->enabled_by_default ? "yes" : "no",
                                     f->default_settings ? f->default_settings : "");
        }
    }
    return text;
}

/// Logs a warning for the first unknown section, and for every unknown key in each feature's section.
///
/// @param groups  Every feature, in groups.
/// @param count   How many groups.
static void warn_about_typos(const WSModSettingsGroup* groups, const size_t count) {
    const char* names[MAX_FEATURES + 1];
    size_t n = 0;
    bool all = true; // every feature's name fits in names
    unsigned line;
    for (size_t g = 0; g < count; g++) {
        for (size_t i = 0; i < groups[g].count; i++) {
            const WSModFeature* f = groups[g].features[i];
            if (n < MAX_FEATURES) {
                names[n++] = f->name;
            }
            else {
                all = false;
            }

            const WSModIniSection section = {&g_ini, f->name};
            const char* key = wsmod_ini_section_unknown_key(&section, f->keys, &line);
            if (key) {
                wsmod_log("settings: [%s] line %u: unknown key '%s', ignored", f->name, line, key);
            }
        }
    }
    names[n] = nullptr;

    if (all) {
        const char* unknown = wsmod_ini_unknown_section(&g_ini, names, &line);
        if (unknown) {
            wsmod_log("settings: line %u: unknown section [%s], ignored", line, unknown);
        }
    }
}

/// Reads the file or creates it, then parses whatever text results.
void wsmod_settings_load(const WSModSettingsGroup* groups, const size_t count) {
    char path[WSMOD_MAX_PATH];
    char error[256];

    g_usable = false;
    if (!wsmod_files_install_path(SETTINGS_PATH, path, sizeof path)) {
        wsmod_log("settings: path too long, features use their defaults");
        return;
    }

    char* text = wsmod_files_read_text(path);
    if (!text) {
        if (wsmod_files_exists(path)) {
            wsmod_log("settings: cannot read %s, features that need valid settings will do nothing", SETTINGS_PATH);
            return;
        }

        text = build_default_text(groups, count);
        if (!text) {
            wsmod_log("settings: out of memory, features use their defaults");
            return;
        }
        if (wsmod_files_create_text(path, text)) {
            wsmod_log("settings: created %s with the default settings", SETTINGS_PATH);
        }
        else {
            wsmod_log("settings: could not create %s, using the default settings", SETTINGS_PATH);
        }
    }

    g_usable = wsmod_ini_parse(text, &g_ini, error, sizeof error);
    free(text);
    if (!g_usable) {
        wsmod_log("settings: %s rejected, features that need valid settings will do nothing (%s)", SETTINGS_PATH,
                  error);
        return;
    }
    warn_about_typos(groups, count);
}

/// Pairs the name with the loaded document, or with nothing if the file could not be used.
WSModIniSection wsmod_settings_section(const char* name) {
    const WSModIniSection section = {g_usable ? &g_ini : nullptr, name};
    return section;
}
