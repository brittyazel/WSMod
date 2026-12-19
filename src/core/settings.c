// settings.c - loading wsmod/settings.ini and wsmod/diagnostics.ini
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "settings.h"

#include "../platform/files.h"
#include "../platform/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SETTINGS_FILE "settings.ini"
#define DIAGNOSTICS_FILE "diagnostics.ini"

static constexpr int MAX_FEATURES = 64;

/// One of the two files: where it is, what it holds once loaded, and whether that could be used.
typedef struct {
    const char* name; ///< As the log names it.
    const char* relative; ///< Its path in the game's folder.
    WSModIni ini;
    bool usable; ///< False: missing and not created, or there but unreadable or with a mistake.
} SettingsFile;

static SettingsFile g_settings = {.name = SETTINGS_FILE, .relative = "wsmod\\" SETTINGS_FILE};
static SettingsFile g_diagnostics = {.name = DIAGNOSTICS_FILE, .relative = "wsmod\\" DIAGNOSTICS_FILE};
/// The diagnostic features, whose own file is diagnostics.ini.
static const WSModSettingsGroup* g_diagnostic_group;

/// Text being written: a buffer grown as needed. `text` is nullptr once memory ran out.
typedef struct {
    char* text;
    size_t used;
    size_t size;
} Writer;

/// Appends `piece` to the text, doubling the buffer until it fits; when memory runs out the text is freed and set to
/// nullptr, and every later append does nothing.
///
/// @param w      The text being written.
/// @param piece  The text to append, or nullptr for nothing.
static void put(Writer* w, const char* piece) {
    if (!w->text || !piece) {
        return;
    }
    const size_t length = strlen(piece);
    if (w->used + length + 1 > w->size) {
        size_t size = w->size * 2;
        while (w->used + length + 1 > size) {
            size *= 2;
        }
        char* grown = realloc(w->text, size);
        if (!grown) {
            free(w->text);
            w->text = nullptr;
            return;
        }
        w->text = grown;
        w->size = size;
    }
    memcpy(w->text + w->used, piece, length + 1);
    w->used += length;
}

/// Looks a key up in settings.ini alone (not diagnostics.ini).
///
/// @param name  The feature's section.
/// @param key   The key.
/// @return The value settings.ini gives `key` in section `name`, or nullptr (not set, or settings.ini not loaded).
static const char* settings_value(const char* name, const char* key) {
    const WSModIniSection section = {.ini = g_settings.usable ? &g_settings.ini : nullptr, .name = name};
    return wsmod_ini_section_get(&section, key, nullptr);
}

/// Appends default text for a section, line by line. With `carry`, each "key = value" line takes the value
/// settings.ini gives the key instead, when it gives one (a new diagnostics.ini keeps what an older settings.ini set).
///
/// @param w      The text being written.
/// @param name   The feature's section, to look the carried values up in.
/// @param text   The default lines, each ending with a newline; nullptr for none.
/// @param carry  Whether settings.ini's values replace the defaults.
static void put_settings(Writer* w, const char* name, const char* text, const bool carry) {
    if (!text) {
        return;
    }
    char line[512];
    while (*text) {
        const char* end = strchr(text, '\n');
        const size_t length = end ? (size_t)(end - text) : strlen(text);
        const size_t n = length < sizeof line - 1 ? length : sizeof line - 1;
        memcpy(line, text, n);
        line[n] = '\0';
        text += length + (end ? 1 : 0);
        // "key = value", or "key =" for an empty default
        char* equals = strstr(line, " =");
        const bool setting = equals && (equals[2] == ' ' || equals[2] == '\0');
        const char* carried = nullptr;
        if (carry && line[0] != '#' && setting) {
            *equals = '\0'; // the key alone, to look it up
            carried = settings_value(name, line);
            if (!carried) {
                *equals = ' ';
            }
        }
        put(w, line);
        if (carried) {
            put(w, " = ");
            put(w, carried);
        }
        put(w, "\n");
    }
}

/// Appends a feature's whole section: its description, [name], `enabled` and its default settings.
///
/// @param w      The text being written.
/// @param f      The feature.
/// @param carry  Whether the values settings.ini gives replace the defaults (see put_settings).
static void put_feature(Writer* w, const WSModFeature* f, const bool carry) {
    put(w, "\n");
    put(w, f->description);
    put(w, "[");
    put(w, f->name);
    put(w, "]\n");
    put_settings(w, f->name, f->enabled_by_default ? "enabled = yes\n" : "enabled = no\n", carry);
    put_settings(w, f->name, f->default_settings, carry);
}

/// Builds the text of a new settings.ini: an explanation, then each group's banner and its features' [section]s with
/// their defaults.
///
/// @param groups  The groups, in the order they are written.
/// @param count   How many groups.
/// @return The text (the caller frees it with free()), or nullptr if memory ran out.
static char* settings_text(const WSModSettingsGroup* groups, const size_t count) {
    Writer w = {.text = malloc(4096), .size = 4096};
    if (w.text) {
        w.text[0] = '\0';
    }
    put(&w,
        "# WSMod settings\n"
        "#\n"
        "# One [section] per feature. Every feature starts with \"enabled = yes\" or \"enabled = no\"; change it to\n"
        "# switch the feature on or off. A line starting with # is a comment. The loader creates this file the\n"
        "# first time the game starts and never overwrites it; a feature that is missing from it uses its\n"
        "# defaults. Delete the file to get a fresh one. What is only for finding out how the game works, or for\n"
        "# debugging, is in " DIAGNOSTICS_FILE " next to it: nothing there is needed to play.\n");
    for (size_t g = 0; g < count; g++) {
        put(&w, "\n");
        put(&w, groups[g].banner);
        for (size_t i = 0; i < groups[g].count; i++) {
            put_feature(&w, groups[g].features[i], false);
        }
    }
    return w.text;
}

/// Builds the text of a new diagnostics.ini: an explanation, the diagnostic features' [section]s, then a [section] with
/// the debugging keys of each feature of settings.ini that has some; every value as settings.ini sets it, if it does.
///
/// @param groups       The groups of settings.ini, whose features' debugging keys are written.
/// @param count        How many groups.
/// @param diagnostics  The diagnostic features, written first.
/// @return The text (the caller frees it with free()), or nullptr if memory ran out.
static char* diagnostics_text(const WSModSettingsGroup* groups, const size_t count,
                              const WSModSettingsGroup* diagnostics) {
    Writer w = {.text = malloc(4096), .size = 4096};
    if (w.text) {
        w.text[0] = '\0';
    }
    put(&w,
        "# WSMod diagnostics\n"
        "#\n"
        "# For finding out how the game works, and for debugging WSMod: nothing here is needed to play, and much of\n"
        "# it fills wsmod.log or makes the game look broken, so leave it off to play. The diagnostic features come\n"
        "# first, each switched on with \"enabled = yes\"; then the debugging keys of the features in settings.ini,\n"
        "# each under that feature's [section] (a key here wins over the same key in settings.ini). The loader\n"
        "# creates this file the first time the game starts and never overwrites it. Delete it to get a fresh one.\n");
    put(&w, "\n");
    put(&w, diagnostics->banner);
    for (size_t i = 0; i < diagnostics->count; i++) {
        put_feature(&w, diagnostics->features[i], true);
    }
    put(&w, "\n" WSMOD_SETTINGS_RULE "# DEBUGGING: the features in " SETTINGS_FILE ", logging what they do or showing "
        "their work.\n" WSMOD_SETTINGS_RULE);
    for (size_t g = 0; g < count; g++) {
        for (size_t i = 0; i < groups[g].count; i++) {
            const WSModFeature* f = groups[g].features[i];
            if (f->diagnostics_settings) {
                put(&w, "\n[");
                put(&w, f->name);
                put(&w, "]\n");
                put_settings(&w, f->name, f->diagnostics_settings, true);
            }
        }
    }
    return w.text;
}

/// Logs a warning for the first unknown section of `file`, and for the first unknown key in each feature's section.
///
/// @param file      A loaded, usable file.
/// @param features  Every feature, of both files.
/// @param count     How many features; at most MAX_FEATURES.
static void warn_about_typos(const SettingsFile* file, const WSModFeature* const* features, const size_t count) {
    const char* names[MAX_FEATURES + 1];
    unsigned line;
    for (size_t i = 0; i < count; i++) {
        names[i] = features[i]->name;
        const WSModIniSection section = {.ini = &file->ini, .name = features[i]->name};
        const char* key = wsmod_ini_section_unknown_key(&section, features[i]->keys, &line);
        if (key) {
            wsmod_log("settings: %s [%s] line %u: unknown key '%s', ignored", file->name, features[i]->name, line,
                      key);
        }
    }
    names[count] = nullptr;
    const char* unknown = wsmod_ini_unknown_section(&file->ini, names, &line);
    if (unknown) {
        wsmod_log("settings: %s line %u: unknown section [%s], ignored", file->name, line, unknown);
    }
}

/// Logs each key that settings.ini sets differently from diagnostics.ini, which wins: a change made to settings.ini's
/// copy (left there by an older version) does nothing.
static void warn_about_overrides() {
    for (size_t i = 0; i < g_settings.ini.count; i++) {
        const WSModIniEntry* entry = &g_settings.ini.entries[i];
        const WSModIniSection section = {.ini = &g_diagnostics.ini, .name = entry->section};
        unsigned line = 0;
        const char* value = wsmod_ini_section_get(&section, entry->key, &line);
        if (value && strcmp(value, entry->value) != 0) {
            wsmod_log("settings: [%s] %s is %s in " SETTINGS_FILE " (line %u) but %s in " DIAGNOSTICS_FILE
                      " (line %u), which is used", entry->section, entry->key, entry->value, entry->line, value,
                      line);
        }
    }
}

/// Reads `file`, or creates it from `text` when it is missing, then parses what results; sets `file->usable`.
///
/// @param file  The file.
/// @param text  The text of a new file, or nullptr if building it ran out of memory. Freed here.
static void load_file(SettingsFile* file, char* text) {
    char path[WSMOD_MAX_PATH];
    char error[256];
    file->usable = false;
    if (!wsmod_files_install_path(file->relative, path, sizeof path)) {
        wsmod_log("settings: path too long, %s is not read", file->relative);
        free(text);
        return;
    }
    char* read = wsmod_files_read_text(path);
    if (!read) {
        if (wsmod_files_exists(path)) {
            wsmod_log("settings: cannot read %s, features that need valid settings will do nothing", file->relative);
            free(text);
            return;
        }
        if (!text) {
            wsmod_log("settings: out of memory, %s is not made and its defaults are used", file->relative);
            return;
        }
        if (wsmod_files_create_text(path, text)) {
            wsmod_log("settings: created %s with the default settings", file->relative);
        }
        else {
            wsmod_log("settings: could not create %s, using the default settings", file->relative);
        }
        read = text;
        text = nullptr;
    }
    free(text);
    file->usable = wsmod_ini_parse(read, &file->ini, error, sizeof error);
    free(read);
    if (!file->usable) {
        wsmod_log("settings: %s rejected, features that need valid settings will do nothing (%s)", file->relative,
                  error);
        return;
    }
    file->ini.name = file->name;
}

/// Reads or creates both files, then warns about typos in each: every feature's section may be in either (a
/// settings.ini made by an older version still has the diagnostics and the debugging keys).
void wsmod_settings_load(const WSModSettingsGroup* groups, const size_t count,
                         const WSModSettingsGroup* diagnostics) {
    g_diagnostic_group = diagnostics;
    load_file(&g_settings, settings_text(groups, count));
    load_file(&g_diagnostics, diagnostics_text(groups, count, diagnostics));

    const WSModFeature* features[MAX_FEATURES];
    size_t n = 0;
    for (size_t g = 0; g <= count; g++) {
        const WSModSettingsGroup* group = g < count ? &groups[g] : diagnostics;
        for (size_t i = 0; i < group->count && n < MAX_FEATURES; i++) {
            features[n++] = group->features[i];
        }
    }
    const SettingsFile* files[] = {&g_settings, &g_diagnostics};
    for (size_t i = 0; i < 2; i++) {
        if (files[i]->usable) {
            warn_about_typos(files[i], features, n);
        }
    }
    if (g_settings.usable && g_diagnostics.usable) {
        warn_about_overrides();
    }
}

/// Pairs the name with both documents: diagnostics.ini's looked in first.
WSModIniSection wsmod_settings_section(const char* name) {
    const WSModIniSection section = {
            .ini = g_settings.usable ? &g_settings.ini : nullptr,
            .name = name,
            .first = g_diagnostics.usable ? &g_diagnostics.ini : nullptr,
        };
    return section;
}

/// The file whose section has the key; else the feature's own file: diagnostics.ini for the diagnostic group's.
const char* wsmod_settings_file(const char* name, const char* key) {
    const SettingsFile* files[] = {&g_diagnostics, &g_settings};
    for (size_t i = 0; i < 2; i++) {
        const WSModIniSection section = {.ini = files[i]->usable ? &files[i]->ini : nullptr, .name = name};
        if (wsmod_ini_section_get(&section, key, nullptr)) {
            return files[i]->name;
        }
    }
    for (size_t i = 0; g_diagnostic_group && i < g_diagnostic_group->count; i++) {
        if (!strcmp(g_diagnostic_group->features[i]->name, name)) {
            return DIAGNOSTICS_FILE;
        }
    }
    return SETTINGS_FILE;
}
