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

/// Checks a section name: letters, digits and underscores only.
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
        if (!strcmp(ini->entries[i].section, section) && !strcmp(ini->entries[i].key, key)) {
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
    char* p = out->text;

    while (*p) {
        char* line = p;
        const size_t n = strcspn(p, "\n");
        const bool last = p[n] == '\0';
        p[n] = '\0';
        p += last ? n : n + 1;
        line_no++;

        wsmod_text_strip_comment(line);
        char* s = wsmod_text_trim(line);
        if (*s == '\0') {
            continue;
        }

        if (*s == '[') {
            char* close = strchr(s, ']');
            if (!close || close[1] != '\0') {
                fail(err, err_size, line_no, "bad section header", s);
                goto reject;
            }
            *close = '\0';
            char* name = wsmod_text_trim(s + 1);
            if (!valid_section_name(name)) {
                fail(err, err_size, line_no, "bad section name (letters, digits and _ only)", name);
                goto reject;
            }
            section = name;
            continue;
        }

        if (!section) {
            fail(err, err_size, line_no, "setting outside any [section]", s);
            goto reject;
        }
        char* eq = strchr(s, '=');
        if (!eq) {
            fail(err, err_size, line_no, "expected key = value", s);
            goto reject;
        }
        *eq = '\0';
        char* key = wsmod_text_trim(s);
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
        out->entries[out->count++] = entry;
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
        for (size_t n = 0; names[n] && !known; n++) {
            known = !strcmp(ini->entries[i].section, names[n]);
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

/// Looks the key up in the section's document.
const char* wsmod_ini_section_get(const WSModIniSection* section, const char* key, unsigned* line) {
    if (!section->ini) {
        return nullptr;
    }
    const WSModIniEntry* entry = find(section->ini, section->name, key);
    if (!entry) {
        return nullptr;
    }
    if (line) {
        *line = entry->line;
    }
    return entry->value;
}

/// Reads yes/no/true/false/1/0; leaves `value` alone if the key is not set.
bool wsmod_ini_section_flag(const WSModIniSection* section, const char* key, bool* value, char* err,
                            const size_t err_size) {
    unsigned line = 0;
    const char* text = wsmod_ini_section_get(section, key, &line);
    if (!text) {
        return true;
    }
    if (!wsmod_text_compare_nocase(text, "yes") || !wsmod_text_compare_nocase(text, "true") || !strcmp(text, "1")) {
        *value = true;
        return true;
    }
    if (!wsmod_text_compare_nocase(text, "no") || !wsmod_text_compare_nocase(text, "false") || !strcmp(text, "0")) {
        *value = false;
        return true;
    }
    snprintf(err, err_size, "line %u: %s: expected yes or no: %s", line, key, text);
    return false;
}

/// Accepts only digits (no sign, no spaces, no text after them) and checks the range.
bool wsmod_ini_section_uint(const WSModIniSection* section, const char* key, const uint32_t minimum,
                            const uint32_t maximum, uint32_t* value, char* err, const size_t err_size) {
    unsigned line = 0;
    const char* text = wsmod_ini_section_get(section, key, &line);
    if (!text) {
        return true;
    }
    char* end = nullptr;
    errno = 0;
    const unsigned long long parsed = strtoull(text, &end, 10);
    if (*text >= '0' && *text <= '9' && *end == '\0' && errno == 0 && parsed >= minimum && parsed <= maximum) {
        *value = (uint32_t)parsed;
        return true;
    }
    snprintf(err, err_size, "line %u: %s: expected a number from %u to %u: %s", line, key, (unsigned)minimum,
             (unsigned)maximum, text);
    return false;
}

/// auto, or what wsmod_ini_section_uint accepts, with a message that names both.
bool wsmod_ini_section_uint_or_auto(const WSModIniSection* section, const char* key, const uint32_t minimum,
                                    const uint32_t maximum, bool* automatic, uint32_t* value, char* err,
                                    const size_t err_size) {
    unsigned line = 0;
    const char* text = wsmod_ini_section_get(section, key, &line);
    if (!text) {
        return true;
    }
    if (!wsmod_text_compare_nocase(text, "auto")) {
        *automatic = true;
        return true;
    }
    if (wsmod_ini_section_uint(section, key, minimum, maximum, value, err, err_size)) {
        *automatic = false;
        return true;
    }
    snprintf(err, err_size, "line %u: %s: expected auto or a number from %u to %u: %s", line, key,
             (unsigned)minimum, (unsigned)maximum, text);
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
        if (strcmp(entry->section, section->name) != 0 || !strcmp(entry->key, "enabled")) {
            continue;
        }
        bool is_known = false;
        for (size_t k = 0; known && known[k] && !is_known; k++) {
            is_known = !strcmp(entry->key, known[k]);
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
