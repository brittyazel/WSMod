// settings.c - loading wsmod/settings.ini and wsmod/diagnostics.ini
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "settings.h"

#include "settings_update.h"

#include "../platform/files.h"
#include "../platform/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef WSMOD_VERSION
#define WSMOD_VERSION "unknown"
#endif

#define SETTINGS_FILE "settings.ini"
#define DIAGNOSTICS_FILE "diagnostics.ini"

static constexpr int MAX_FEATURES = 64;

/// The most characters of a version kept from a file's first line.
static constexpr size_t VERSION_SIZE = 32;
/// How many backups of one version a file may have (".bak", then ".2.bak" up to this).
static constexpr int MAX_BACKUPS = 9;

/// One of the two files: where it is, what it holds once loaded, and whether that could be used.
typedef struct {
    const char* name; ///< As the log names it.
    const char* relative; ///< Its path in the game's folder.
    WSModIni ini;
    bool usable; ///< False: missing and not created, or there but unreadable or with a mistake.
    char problem[256]; ///< Why it is not.
    // when another version's file was replaced at this start
    bool updated; ///< It was: `old` holds what it set.
    WSModIni old; ///< The replaced file, parsed.
    char old_version[VERSION_SIZE]; ///< The version that made it; "" if it did not say.
} SettingsFile;

/// Where a new file's values come from instead of the defaults: up to two older documents, looked in in order, each
/// with the version that made it; and how many values were taken.
typedef struct {
    const WSModIni* ini[2]; ///< nullptr: none.
    const char* version[2]; ///< "" if the file did not say.
    unsigned kept; ///< Values taken that differ from the default.
    unsigned reset; ///< Old defaults left for the new one (WSModDefaultChange).
} Carry;

static SettingsFile g_settings = {.name = SETTINGS_FILE, .relative = "wsmod\\" SETTINGS_FILE};
static SettingsFile g_diagnostics = {.name = DIAGNOSTICS_FILE, .relative = "wsmod\\" DIAGNOSTICS_FILE};
/// The diagnostic features, whose own file is diagnostics.ini.
static const WSModSettingsGroup* g_diagnostic_group;
/// The groups of settings.ini, in the order they are written.
static const WSModSettingsGroup* g_groups;
static size_t g_group_count;

/// Text being written: a buffer grown as needed. `text` is nullptr once memory ran out.
typedef struct {
    char* text;
    size_t used;
    size_t size;
} Writer;

/// Appends `piece` to the text, doubling the buffer until it fits; when memory runs out the text is freed and set to
/// nullptr, and every later append does nothing.
///
/// @param writer  The text being written.
/// @param piece   The text to append, or nullptr for nothing.
static void put(Writer* writer, const char* piece) {
    if (!writer->text || !piece) {
        return;
    }
    const size_t length = strlen(piece);
    if (writer->used + length + 1 > writer->size) {
        size_t size = writer->size * 2;
        while (writer->used + length + 1 > size) {
            size *= 2;
        }
        char* grown = realloc(writer->text, size);
        if (!grown) {
            free(writer->text);
            writer->text = nullptr;
            return;
        }
        writer->text = grown;
        writer->size = size;
    }
    memcpy(writer->text + writer->used, piece, length + 1);
    writer->used += length;
}

/// Finds the value the older documents of `carry` give a key: the first that sets it, under the feature's name or the
/// one it had before.
///
/// @param carry    Where to look.
/// @param feature  The feature whose section it is.
/// @param key      The key.
/// @param version  Receives the version of the document it came from.
/// @return The value, or nullptr if none sets it.
static const char* carried_value(const Carry* carry, const WSModFeature* feature, const char* key,
                                 const char** version) {
    for (size_t i = 0; i < 2; i++) {
        const WSModIniSection section = {.ini = carry->ini[i], .name = feature->name};
        const char* value = wsmod_ini_section_get(&section, key, nullptr);
        if (!value && feature->former_name) {
            const WSModIniSection former = {.ini = carry->ini[i], .name = feature->former_name};
            value = wsmod_ini_section_get(&former, key, nullptr);
        }
        if (value) {
            *version = carry->version[i];
            return value;
        }
    }
    return nullptr;
}

/// Appends default text for a feature's section, line by line. With `carry`, each "key = value" line takes the value
/// an older document gives the key instead, when it gives one and it is the player's (wsmod_settings_update_keeps).
///
/// @param writer   The text being written.
/// @param feature  The feature whose section it is.
/// @param text     The default lines, each ending with a newline; nullptr for none.
/// @param carry    Where values replacing the defaults come from, counted there; nullptr for the defaults alone.
static void put_settings(Writer* writer, const WSModFeature* feature, const char* text, Carry* carry) {
    if (!text) {
        return;
    }
    char line[512];
    while (*text) {
        const char* end = strchr(text, '\n');
        const size_t length = end ? (size_t)(end - text) : strlen(text);
        const size_t kept = length < sizeof line - 1 ? length : sizeof line - 1;
        memcpy(line, text, kept);
        line[kept] = '\0';
        text += length + (end ? 1 : 0);
        // "key = value", or "key =" for an empty default
        char* equals = strstr(line, " =");
        const bool setting = equals && (equals[2] == ' ' || equals[2] == '\0');
        const char* carried = nullptr;
        if (carry && line[0] != '#' && setting) {
            *equals = '\0'; // the key alone, to look it up
            const char* version = "";
            carried = carried_value(carry, feature, line, &version);
            const char* fallback = equals[2] == ' ' ? equals + 3 : "";
            if (carried && !wsmod_settings_update_keeps(feature, line, carried, version)) {
                if (strcmp(carried, fallback) != 0) {
                    carry->reset++;
                }
                carried = nullptr;
            }
            else if (carried) {
                if (strcmp(carried, fallback) != 0) {
                    carry->kept++;
                }
            }
            if (!carried) {
                *equals = ' ';
            }
        }
        put(writer, line);
        if (carried) {
            put(writer, " = ");
            put(writer, carried);
        }
        put(writer, "\n");
    }
}

/// Appends a feature's whole section: its description, [name], `enabled`, and its default settings.
///
/// @param writer   The text being written.
/// @param feature  The feature.
/// @param carry    Where values replacing the defaults come from (see put_settings); nullptr for none.
static void put_feature(Writer* writer, const WSModFeature* feature, Carry* carry) {
    put(writer, "\n");
    put(writer, feature->description);
    put(writer, "[");
    put(writer, feature->name);
    put(writer, "]\n");
    put_settings(writer, feature, feature->enabled_by_default ? "enabled = yes\n" : "enabled = no\n", carry);
    put_settings(writer, feature, feature->default_settings, carry);
}

/// Builds the text of a new settings.ini: the version that made it, an explanation, then each group's banner and its
/// features' [section]s with their defaults (or the values `carry` gives).
///
/// @param carry  Where values replacing the defaults come from; nullptr for none.
/// @return The text (the caller frees it with free()), or nullptr if memory ran out.
static char* settings_text(Carry* carry) {
    Writer writer = {.text = malloc(4096), .size = 4096};
    if (writer.text) {
        writer.text[0] = '\0';
    }
    put(&writer,
        "# WSMod " WSMOD_VERSION " settings\n"
        "#\n"
        "# One [section] per feature. Every feature starts with \"enabled = yes\" or \"enabled = no\"; change it to\n"
        "# switch the feature on or off. A line starting with # is a comment. The loader creates this file the\n"
        "# first time the game starts; a feature that is missing from it uses its defaults. Delete the file to get a\n"
        "# fresh one. When another version of WSMod starts, it keeps this file as " SETTINGS_FILE ".<version>.bak\n"
        "# and makes a new one with the values you changed (keep the first line, which says the version). What is\n"
        "# only for finding out how the game works, or for debugging, is in " DIAGNOSTICS_FILE " next to it: nothing\n"
        "# there is needed to play.\n");
    for (size_t group_index = 0; group_index < g_group_count; group_index++) {
        put(&writer, "\n");
        put(&writer, g_groups[group_index].banner);
        for (size_t i = 0; i < g_groups[group_index].count; i++) {
            put_feature(&writer, g_groups[group_index].features[i], carry);
        }
    }
    return writer.text;
}

/// Builds the text of a new diagnostics.ini: the version that made it, an explanation, the diagnostic features'
/// [section]s, then a [section] with the debugging keys of each feature of settings.ini that has some; each value as
/// `carry` gives it, if it does.
///
/// @param carry  Where values replacing the defaults come from; nullptr for none.
/// @return The text (the caller frees it with free()), or nullptr if memory ran out.
static char* diagnostics_text(Carry* carry) {
    const WSModSettingsGroup* diagnostics = g_diagnostic_group;
    Writer writer = {.text = malloc(4096), .size = 4096};
    if (writer.text) {
        writer.text[0] = '\0';
    }
    put(&writer,
        "# WSMod " WSMOD_VERSION " diagnostics\n"
        "#\n"
        "# For finding out how the game works, and for debugging WSMod: nothing here is needed to play, and much of\n"
        "# it fills wsmod.log or makes the game look broken, so leave it off to play. The diagnostic features come\n"
        "# first, each switched on with \"enabled = yes\"; then the debugging keys of the features in settings.ini,\n"
        "# each under that feature's [section] (a key here wins over the same key in settings.ini). The loader\n"
        "# creates this file the first time the game starts; delete it to get a fresh one. When another version of\n"
        "# WSMod starts, it keeps this file as " DIAGNOSTICS_FILE ".<version>.bak and makes a new one with the values\n"
        "# you changed (keep the first line, which says the version).\n");
    put(&writer, "\n");
    put(&writer, diagnostics->banner);
    for (size_t i = 0; i < diagnostics->count; i++) {
        put_feature(&writer, diagnostics->features[i], carry);
    }
    put(&writer, "\n" WSMOD_SETTINGS_RULE "# DEBUGGING: the features in " SETTINGS_FILE ", logging what they do or "
        "showing their work.\n" WSMOD_SETTINGS_RULE);
    for (size_t group_index = 0; group_index < g_group_count; group_index++) {
        for (size_t i = 0; i < g_groups[group_index].count; i++) {
            const WSModFeature* feature = g_groups[group_index].features[i];
            if (feature->diagnostics_settings) {
                put(&writer, "\n[");
                put(&writer, feature->name);
                put(&writer, "]\n");
                put_settings(&writer, feature, feature->diagnostics_settings, carry);
            }
        }
    }
    return writer.text;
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

/// Builds the text of a new file with values from `carry` (settings_text or diagnostics_text).
///
/// @param carry  Where values replacing the defaults come from; nullptr for none.
/// @return The text (the caller frees it with free()), or nullptr if memory ran out.
typedef char* MakeText(Carry* carry);

/// Renames a file made by another version to "<file>.<version>.bak" (".unversioned.bak" if it did not say), or
/// ".<version>.<n>.bak" when that is taken.
///
/// @param path     The file's full path.
/// @param version  The version that made it; "".
/// @param out      Receives the backup's full path.
/// @param size     Size of `out`.
/// @return False if no free name worked, or the rename failed.
static bool back_up(const char* path, const char* version, char* out, const size_t size) {
    const char* label = version[0] ? version : "unversioned";
    for (int number = 1; number <= MAX_BACKUPS; number++) {
        const int written = number == 1
                                ? snprintf(out, size, "%s.%s.bak", path, label)
                                : snprintf(out, size, "%s.%s.%d.bak", path, label, number);
        if (written < 0 || (size_t)written >= size) {
            return false;
        }
        if (!wsmod_files_exists(out)) {
            return wsmod_files_rename(path, out);
        }
    }
    return false;
}

/// Replaces a file made by another version: parses it into `file->old`, renames it to a backup, and writes a new one
/// from `make` with the values the player chose in it (looked up before `carry`'s own documents). A file with a mistake
/// is left as it is.
///
/// @param file     The file.
/// @param path     Its full path.
/// @param read     Its text; freed here, or returned when the file is kept as it was.
/// @param make     Builds the new text.
/// @param carry    Further documents to take values from, after the old file.
/// @return The text to use: the new file's, which is not written when the old one could not be renamed; or `read` itself
///         when that has a mistake.
static char* update_file(SettingsFile* file, const char* path, char* read, MakeText* make, Carry* carry) {
    char error[256];
    const char* made_by = file->old_version[0] ? file->old_version : "an older version";
    if (!wsmod_ini_parse(read, &file->old, error, sizeof error)) {
        // the defaults must not take the place of what the player meant (their server, say): left as it is, the file is
        // rejected like this version's own with a mistake in it, and updated at the first start after it is put right
        wsmod_log("settings: %s is from %s and has a mistake, so it is not updated", file->relative, made_by);
        return read;
    }
    char backup[WSMOD_MAX_PATH + 48];
    const bool kept = back_up(path, file->old_version, backup, sizeof backup);
    free(read);
    file->updated = true;
    // the old file first, then what the caller adds (a settings.ini's values for a new diagnostics.ini)
    Carry with_old = {
            .ini = {&file->old, carry->ini[0]},
            .version = {file->old_version, carry->version[0] ? carry->version[0] : ""}
        };
    char* text = make(&with_old);
    if (!text) {
        wsmod_log("settings: out of memory, the new %s is not made and the defaults are used", file->relative);
        return nullptr;
    }
    if (!kept) {
        // used as it is, what is no setting any more could keep the game from starting
        wsmod_log(
            "settings: %s is from %s and could not be kept as a backup, so it stays; what it sets is used as if it "
            "were from %s", file->relative, made_by, WSMOD_VERSION);
        return text;
    }
    if (!wsmod_files_create_text(path, text)) {
        wsmod_log("settings: could not write the new %s, using it without saving", file->relative);
    }
    wsmod_log("settings: %s was from %s: kept as %s, and a new one made for %s with your settings carried over (%u "
              "differ from the defaults; %u old defaults replaced by new ones)", file->relative, made_by,
              strrchr(backup, '\\') + 1, WSMOD_VERSION, with_old.kept, with_old.reset);
    return text;
}

/// Reads `file`, or creates it when it is missing; a file another version made is replaced (update_file). Then parses
/// what results and sets `file->usable`.
///
/// @param file   The file.
/// @param make   Builds the text of a new file.
/// @param carry  Where a new file's values come from besides an older copy of itself; its first document only.
static void load_file(SettingsFile* file, MakeText* make, Carry* carry) {
    char path[WSMOD_MAX_PATH];
    file->usable = false;
    (void)snprintf(file->problem, sizeof file->problem, "the file could not be made or read");
    if (!wsmod_files_install_path(file->relative, path, sizeof path)) {
        wsmod_log("settings: path too long, %s is not read", file->relative);
        return;
    }
    char* read = wsmod_files_read_text(path);
    if (read) {
        if (!wsmod_settings_update_version(read, file->old_version, sizeof file->old_version) ||
            strcmp(file->old_version, WSMOD_VERSION) != 0) {
            read = update_file(file, path, read, make, carry);
            if (!read) {
                return;
            }
        }
    }
    else {
        if (wsmod_files_exists(path)) {
            wsmod_log("settings: cannot read %s, features that need valid settings will do nothing", file->relative);
            return;
        }
        read = make(carry);
        if (!read) {
            wsmod_log("settings: out of memory, %s is not made and its defaults are used", file->relative);
            return;
        }
        if (wsmod_files_create_text(path, read)) {
            wsmod_log("settings: created %s with the default settings", file->relative);
        }
        else {
            wsmod_log("settings: could not create %s, using the default settings", file->relative);
        }
    }
    file->usable = wsmod_ini_parse(read, &file->ini, file->problem, sizeof file->problem);
    free(read);
    if (!file->usable) {
        wsmod_log("settings: %s rejected, features that need valid settings will do nothing (%s)", file->relative,
                  file->problem);
        return;
    }
    file->ini.name = file->name;
}

/// Reads or creates both files, then warns about typos in each: every feature's section may be in either (a
/// settings.ini made by an older version still has the diagnostics and the debugging keys).
void wsmod_settings_load(const WSModSettingsGroup* groups, const size_t count,
                         const WSModSettingsGroup* diagnostics) {
    g_diagnostic_group = diagnostics;
    g_groups = groups;
    g_group_count = count;
    Carry none = {};
    load_file(&g_settings, settings_text, &none);
    // a new diagnostics.ini also takes the debugging keys settings.ini set (one made before diagnostics.ini existed
    // held them): from the replaced settings.ini when it was just updated
    Carry from_settings = {};
    if (g_settings.updated) {
        from_settings.ini[0] = g_settings.old.text ? &g_settings.old : nullptr;
        from_settings.version[0] = g_settings.old_version;
    }
    else if (g_settings.usable) {
        from_settings.ini[0] = &g_settings.ini;
        from_settings.version[0] = WSMOD_VERSION;
    }
    load_file(&g_diagnostics, diagnostics_text, &from_settings);
    wsmod_ini_free(&g_settings.old);
    wsmod_ini_free(&g_diagnostics.old);

    const WSModFeature* features[MAX_FEATURES];
    size_t feature_count = 0;
    for (size_t group_index = 0; group_index <= count; group_index++) {
        const WSModSettingsGroup* group = group_index < count ? &groups[group_index] : diagnostics;
        for (size_t i = 0; i < group->count && feature_count < MAX_FEATURES; i++) {
            features[feature_count] = group->features[i];
            feature_count++;
        }
    }
    const SettingsFile* files[] = {&g_settings, &g_diagnostics};
    for (size_t i = 0; i < 2; i++) {
        if (files[i]->usable) {
            warn_about_typos(files[i], features, feature_count);
        }
    }
    if (g_settings.usable && g_diagnostics.usable) {
        warn_about_overrides();
    }
}

/// settings.ini's.
const char* wsmod_settings_problem() {
    return g_settings.usable ? nullptr : g_settings.problem;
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
        if (strcmp(g_diagnostic_group->features[i]->name, name) == 0) {
            return DIAGNOSTICS_FILE;
        }
    }
    return SETTINGS_FILE;
}
