// options_check.c - the checks every feature's options get, shared by each feature's test_options.c
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options_check.h"
#include "check.h"

#include <stdio.h>
#include <string.h>

// room for any feature's options
static alignas(16) unsigned char g_options_a[16384];
static alignas(16) unsigned char g_options_b[16384];

/// Builds the document in a static buffer, parses it, and reads the section; a parse failure is printed and counted.
bool read_options(const char* name, const char* body, const OptionsRead read, void* out, char* err,
                  const size_t err_size) {
    static char file[16384];
    snprintf(file, sizeof file, "[%s]\n%s", name, body);
    WSModIni ini;
    char ini_err[160];
    if (!wsmod_ini_parse(file, &ini, ini_err, sizeof ini_err)) {
        printf("FAIL %s: ini did not parse: %s\n", name, ini_err);
        failures++;
        return false;
    }
    const WSModIniSection section = {.ini = &ini, .name = name};
    const bool ok = read(&section, out, err, err_size);
    wsmod_ini_free(&ini);
    return ok;
}

/// Whether the `length` characters at `text` are one of `keys`.
///
/// @param keys    The keys, ending with a nullptr.
/// @param text    Where the characters start.
/// @param length  How many characters.
/// @return True if they are a key.
static bool is_key(const char* const* keys, const char* text, const size_t length) {
    for (; *keys; keys++) {
        if (strlen(*keys) == length && strncmp(*keys, text, length) == 0) {
            return true;
        }
    }
    return false;
}

/// Finds the key a line of default text shows: "key = ..." or, commented out, "# key = ...". Help text such as
/// "# yes = ..." or "# no = ..." is not a key.
///
/// @param line  The line; it runs to the next "\n".
/// @param key   Receives where the key starts, when there is one.
/// @return The key's length, or 0 if the line shows no key.
static size_t key_line(const char* line, const char** key) {
    const char* at = strncmp(line, "# ", 2) == 0 ? line + 2 : line;
    size_t length = 0;
    while ((at[length] >= 'a' && at[length] <= 'z') || (at[length] >= '0' && at[length] <= '9') || at[length] == '_') {
        length++;
    }
    if (length == 0 || strncmp(at + length, " =", 2) != 0) {
        return 0;
    }
    if ((length == 3 && strncmp(at, "yes", 3) == 0) || (length == 2 && strncmp(at, "no", 2) == 0)) {
        return 0; // help text such as "# yes = log ...", not a key
    }
    *key = at;
    return length;
}

/// Checks every key against the default text's "key =" lines, then reads an empty section and the default text and
/// compares the two results byte for byte.
void check_options(const char* name, const char* const* keys, const char* text, const OptionsRead read,
                   const size_t size) {
    char err[256];
    for (const char* const* key = keys; *key; key++) {
        bool shown = false;
        for (const char* line = text; *line; line = strchr(line, '\n') + 1) {
            const char* found = nullptr;
            const size_t length = key_line(line, &found);
            if (length == strlen(*key) && strncmp(found, *key, length) == 0) {
                shown = true;
            }
        }
        if (!shown) {
            printf("FAIL %s: key %s is not shown in the default text\n", name, *key);
            failures++;
        }
    }
    for (const char* line = text; *line; line = strchr(line, '\n') + 1) {
        const char* found = nullptr;
        const size_t length = key_line(line, &found);
        if (length && !is_key(keys, found, length)) {
            printf("FAIL %s: the default text shows \"%.*s\", which is not a key\n", name, (int)length, found);
            failures++;
        }
        if (length && line[0] == '#') {
            printf("FAIL %s: the default text has %.*s commented out\n", name, (int)length, found);
            failures++;
        }
    }

    CHECK(size <= sizeof g_options_a);
    if (!read_options(name, "", read, g_options_a, err, sizeof err)) {
        printf("FAIL %s: an empty section was rejected: %s\n", name, err);
        failures++;
    }
    memset(g_options_b, 0xa5, size);
    if (!read_options(name, text, read, g_options_b, err, sizeof err)) {
        printf("FAIL %s: the default text was rejected: %s\n", name, err);
        failures++;
    }
    else if (memcmp(g_options_a, g_options_b, size) != 0) {
        printf("FAIL %s: the default text does not read back as the defaults\n", name);
        failures++;
    }
}

/// Looks at each "key =" line of both texts: a debug_* key belongs in the diagnostics.ini text, any other in the
/// settings.ini text.
void check_split(const char* name, const char* settings_text, const char* diagnostics_text) {
    const char* const texts[2] = {settings_text, diagnostics_text};
    for (int text_index = 0; text_index < 2; text_index++) {
        for (const char* line = texts[text_index]; *line; line = strchr(line, '\n') + 1) {
            const char* found = nullptr;
            const size_t length = key_line(line, &found);
            const bool debug = length > 6 && strncmp(found, "debug_", 6) == 0;
            if (length && debug != (text_index == 1)) {
                printf("FAIL %s: %.*s belongs in %s\n", name, (int)length, found,
                       debug ? "diagnostics.ini" : "settings.ini");
                failures++;
            }
        }
    }
}

/// Reads `body` and checks that it is refused with `reason` in the message.
bool rejects(const char* name, const OptionsRead read, const char* body, const char* reason) {
    char err[256] = "";
    if (read_options(name, body, read, g_options_b, err, sizeof err)) {
        printf("FAIL %s: accepted %s", name, body);
        failures++;
        return false;
    }
    if (!strstr(err, reason)) {
        printf("FAIL %s: rejected %s with \"%s\", expected \"%s\"\n", name, body, err, reason);
        failures++;
        return false;
    }
    return true;
}
