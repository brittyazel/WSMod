// ini.c - "[section] key = value" reader
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "ini.h"

#include "text.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/// Writes the message "line N: what: detail" into `err`.
///
/// @param err     Receives the message.
/// @param size    Size of `err`, in bytes.
/// @param line    The line number the problem is on.
/// @param what    What is wrong.
/// @param detail  The offending text, or nullptr for none.
static void fail(char* err, const size_t size, const unsigned line, const char* what, const char* detail) {
    snprintf(err, size, "line %u: %s%s%s", line, what, detail ? ": " : "", detail ? detail : "");
}

/// Checks a section name: letters, digits, and underscores only.
///
/// @param name  The section name to check.
/// @return True if the name is valid.
static bool valid_section_name(const char* name) {
    if (*name == '\0') {
        return false;
    }
    for (; *name; name++) {
        if (!isalnum((unsigned char)*name) && *name != '_') {
            return false;
        }
    }
    return true;
}

/// Finds an entry by section and key.
///
/// @param ini      The parsed file.
/// @param section  The section to look in.
/// @param key      The key to look for.
/// @return The entry, or nullptr if there is none.
static const WSModIniEntry* find(const WSModIni* ini, const char* section, const char* key) {
    for (size_t i = 0; i < ini->count; i++) {
        if (strcmp(ini->entries[i].section, section) == 0 && strcmp(ini->entries[i].key, key) == 0) {
            return &ini->entries[i];
        }
    }
    return nullptr;
}

/// Splits the copy of the text into lines in place and records each section header and each key = value line.
bool wsmod_ini_parse(const char* text, WSModIni* out, char* err, const size_t err_size) {
    memset(out, 0, sizeof *out);
    err[0] = '\0';

    out->text = malloc(strlen(text) + 1);
    if (!out->text) {
        snprintf(err, err_size, "out of memory");
        return false;
    }
    strcpy(out->text, text);

    const char* section = nullptr;
    unsigned line_no = 0;
    char* cursor = out->text;

    while (*cursor) {
        char* line = cursor;
        const size_t length = strcspn(cursor, "\n");
        const bool last = cursor[length] == '\0';
        cursor[length] = '\0';
        cursor += last ? length : length + 1;
        line_no++;

        wsmod_text_strip_comment(line);
        char* trimmed = wsmod_text_trim(line);
        if (*trimmed == '\0') {
            continue;
        }

        if (*trimmed == '[') {
            char* close = strchr(trimmed, ']');
            if (!close || close[1] != '\0') {
                fail(err, err_size, line_no, "bad section header", trimmed);
                goto reject;
            }
            *close = '\0';
            char* name = wsmod_text_trim(trimmed + 1);
            if (!valid_section_name(name)) {
                fail(err, err_size, line_no, "bad section name (letters, digits, and _ only)", name);
                goto reject;
            }
            section = name;
            continue;
        }

        if (!section) {
            fail(err, err_size, line_no, "setting outside any [section]", trimmed);
            goto reject;
        }
        char* eq = strchr(trimmed, '=');
        if (!eq) {
            fail(err, err_size, line_no, "expected key = value", trimmed);
            goto reject;
        }
        *eq = '\0';
        char* key = wsmod_text_trim(trimmed);
        char* value = wsmod_text_trim(eq + 1);
        if (*key == '\0') {
            fail(err, err_size, line_no, "missing key", nullptr);
            goto reject;
        }
        if (find(out, section, key)) {
            fail(err, err_size, line_no, "key given twice", key);
            goto reject;
        }
        if (out->count >= (size_t)WSMOD_INI_MAX_ENTRIES) {
            fail(err, err_size, line_no, "too many settings", nullptr);
            goto reject;
        }
        const WSModIniEntry entry = {section, key, value, line_no};
        out->entries[out->count] = entry;
        out->count++;
    }
    return true;

reject:
    wsmod_ini_free(out);
    return false;
}

/// Frees the text copy and empties the document.
void wsmod_ini_free(WSModIni* ini) {
    free(ini->text);
    ini->text = nullptr;
    ini->count = 0;
}

/// Looks for a setting whose section is not in the list.
const char* wsmod_ini_unknown_section(const WSModIni* ini, const char* const* names, unsigned* line) {
    for (size_t i = 0; i < ini->count; i++) {
        bool known = false;
        for (size_t k = 0; names[k] && !known; k++) {
            known = strcmp(ini->entries[i].section, names[k]) == 0;
        }
        if (!known) {
            if (line) {
                *line = ini->entries[i].line;
            }
            return ini->entries[i].section;
        }
    }
    return nullptr;
}

/// True when there is a document behind the section.
bool wsmod_ini_section_usable(const WSModIniSection* section) {
    return section->ini != nullptr;
}

/// Looks the key up in the section's first document, then in its document.
///
/// @param section   The section.
/// @param key       The key.
/// @param document  Receives the document it was found in. May be nullptr.
/// @return The entry, or nullptr.
static const WSModIniEntry* lookup(const WSModIniSection* section, const char* key, const WSModIni** document) {
    const WSModIni* const documents[2] = {section->first, section->ini};
    for (size_t i = 0; i < 2; i++) {
        const WSModIniEntry* entry = documents[i] ? find(documents[i], section->name, key) : nullptr;
        if (entry) {
            if (document) {
                *document = documents[i];
            }
            return entry;
        }
    }
    return nullptr;
}

/// Looks the key up in both documents (lookup) and gives the entry's value and line.
const char* wsmod_ini_section_get(const WSModIniSection* section, const char* key, unsigned* line) {
    const WSModIniEntry* entry = lookup(section, key, nullptr);
    if (!entry) {
        return nullptr;
    }
    if (line) {
        *line = entry->line;
    }
    return entry->value;
}

/// The document and line the lookup finds the key at.
void wsmod_ini_section_where(const WSModIniSection* section, const char* key, char* out, const size_t out_size) {
    const WSModIni* document = nullptr;
    const WSModIniEntry* entry = lookup(section, key, &document);
    const unsigned line = entry ? entry->line : 0;
    if (document && document->name) {
        snprintf(out, out_size, "%s line %u", document->name, line);
    }
    else {
        snprintf(out, out_size, "line %u", line);
    }
}

/// Reads yes/no/true/false/1/0; leaves `value` alone if the key is not set.
bool wsmod_ini_section_flag(const WSModIniSection* section, const char* key, bool* value, char* err,
                            const size_t err_size) {
    const char* text = wsmod_ini_section_get(section, key, nullptr);
    if (!text) {
        return true;
    }
    if (wsmod_text_compare_nocase(text, "yes") == 0 || wsmod_text_compare_nocase(text, "true") == 0 ||
        strcmp(text, "1") == 0) {
        *value = true;
        return true;
    }
    if (wsmod_text_compare_nocase(text, "no") == 0 || wsmod_text_compare_nocase(text, "false") == 0 ||
        strcmp(text, "0") == 0) {
        *value = false;
        return true;
    }
    char at[64];
    wsmod_ini_section_where(section, key, at, sizeof at);
    snprintf(err, err_size, "%s: %s: expected yes or no: %s", at, key, text);
    return false;
}

/// Accepts only digits (no sign, no spaces, no text after them) and checks the range.
bool wsmod_ini_section_uint(const WSModIniSection* section, const char* key, const uint32_t minimum,
                            const uint32_t maximum, uint32_t* value, char* err, const size_t err_size) {
    const char* text = wsmod_ini_section_get(section, key, nullptr);
    if (!text) {
        return true;
    }
    char* end = nullptr;
    errno = 0;
    const unsigned long long parsed = strtoull(text, &end, 10);
    const bool only_digits = *text >= '0' && *text <= '9' && *end == '\0';
    const bool in_range = errno == 0 && parsed >= minimum && parsed <= maximum;
    if (only_digits && in_range) {
        *value = (uint32_t)parsed;
        return true;
    }
    char at[64];
    wsmod_ini_section_where(section, key, at, sizeof at);
    snprintf(err, err_size, "%s: %s: expected a number from %u to %u: %s", at, key, (unsigned)minimum,
             (unsigned)maximum, text);
    return false;
}

/// auto, or what wsmod_ini_section_uint accepts, with a message that names both.
bool wsmod_ini_section_uint_or_auto(const WSModIniSection* section, const char* key, const uint32_t minimum,
                                    const uint32_t maximum, bool* automatic, uint32_t* value, char* err,
                                    const size_t err_size) {
    const char* text = wsmod_ini_section_get(section, key, nullptr);
    if (!text) {
        return true;
    }
    if (wsmod_text_compare_nocase(text, "auto") == 0) {
        *automatic = true;
        return true;
    }
    if (wsmod_ini_section_uint(section, key, minimum, maximum, value, err, err_size)) {
        *automatic = false;
        return true;
    }
    char at[64];
    wsmod_ini_section_where(section, key, at, sizeof at);
    snprintf(err, err_size, "%s: %s: expected auto or a number from %u to %u: %s", at, key, (unsigned)minimum,
             (unsigned)maximum, text);
    return false;
}

/// Looks for a key in the section that is neither `enabled` nor in the list.
const char* wsmod_ini_section_unknown_key(const WSModIniSection* section, const char* const* known,
                                          unsigned* line) {
    if (!section->ini) {
        return nullptr;
    }
    for (size_t i = 0; i < section->ini->count; i++) {
        const WSModIniEntry* entry = &section->ini->entries[i];
        if (strcmp(entry->section, section->name) != 0 || strcmp(entry->key, "enabled") == 0) {
            continue;
        }
        bool is_known = false;
        for (size_t k = 0; known && known[k] && !is_known; k++) {
            is_known = strcmp(entry->key, known[k]) == 0;
        }
        if (!is_known) {
            if (line) {
                *line = entry->line;
            }
            return entry->key;
        }
    }
    return nullptr;
}
