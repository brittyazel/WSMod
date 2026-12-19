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

// read_options: parses "[name]\n" + `body` and reads the section with `read` into `out`. Returns whether the section
// was accepted; a document that does not parse is a test failure.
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

// is_key: whether the `length` characters at `text` are one of `keys`
static bool is_key(const char* const* keys, const char* text, const size_t length) {
    for (; *keys; keys++) {
        if (strlen(*keys) == length && !strncmp(*keys, text, length)) {
            return true;
        }
    }
    return false;
}

// key_line: if `line` is "key = ..." or "# key = ...", the key's length and where it starts; else 0
static size_t key_line(const char* line, const char** key) {
    const char* at = !strncmp(line, "# ", 2) ? line + 2 : line;
    size_t n = 0;
    while ((at[n] >= 'a' && at[n] <= 'z') || (at[n] >= '0' && at[n] <= '9') || at[n] == '_') {
        n++;
    }
    if (n == 0 || strncmp(at + n, " =", 2) != 0) {
        return 0;
    }
    if ((n == 3 && !strncmp(at, "yes", 3)) || (n == 2 && !strncmp(at, "no", 2))) {
        return 0; // help text such as "# yes = log ...", not a key
    }
    *key = at;
    return n;
}

// check_options: the checks every feature's options get.
// - Each key is shown in the default text (unless `text_sets_values`: url_mapper's rules), each "key =" line there
//   is a key, and none is commented out: a new settings.ini shows every setting with its value.
// - The default text reads back as the defaults (what an empty section gives), unless `text_sets_values` (the text
//   is meant to set values: url_mapper's rules).
void check_options(const char* name, const char* const* keys, const char* text, const OptionsRead read,
                   const size_t size, const bool text_sets_values) {
    char err[256];
    for (const char* const* key = keys; *key && !text_sets_values; key++) {
        bool shown = false;
        for (const char* line = text; *line; line = strchr(line, '\n') + 1) {
            const char* found = nullptr;
            const size_t n = key_line(line, &found);
            shown |= n == strlen(*key) && !strncmp(found, *key, n);
        }
        if (!shown) {
            printf("FAIL %s: key %s is not shown in the default text\n", name, *key);
            failures++;
        }
    }
    for (const char* line = text; *line; line = strchr(line, '\n') + 1) {
        const char* found = nullptr;
        const size_t n = key_line(line, &found);
        if (n && !is_key(keys, found, n)) {
            printf("FAIL %s: the default text shows \"%.*s\", which is not a key\n", name, (int)n, found);
            failures++;
        }
        if (n && line[0] == '#') {
            printf("FAIL %s: the default text has %.*s commented out\n", name, (int)n, found);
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
    else if (!text_sets_values && memcmp(g_options_a, g_options_b, size) != 0) {
        printf("FAIL %s: the default text does not read back as the defaults\n", name);
        failures++;
    }
}

// check_split: no debug_* key in the settings.ini text, and only debug_* keys in the diagnostics.ini text
void check_split(const char* name, const char* settings_text, const char* diagnostics_text) {
    const char* const texts[2] = {settings_text, diagnostics_text};
    for (int t = 0; t < 2; t++) {
        for (const char* line = texts[t]; *line; line = strchr(line, '\n') + 1) {
            const char* found = nullptr;
            const size_t n = key_line(line, &found);
            const bool debug = n > 6 && !strncmp(found, "debug_", 6);
            if (n && debug != (t == 1)) {
                printf("FAIL %s: %.*s belongs in %s\n", name, (int)n, found,
                       debug ? "diagnostics.ini" : "settings.ini");
                failures++;
            }
        }
    }
}

// rejects: `body` in [name] is refused with a message that contains `reason`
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
