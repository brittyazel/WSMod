// server_config.c - the WildStar Custom Server setting
//
// Parser, validation and defaults for wsmod/server.ini (Bezgelor by default), the text of the file
// the loader creates, and the client argument string. Pure C, unit-tested on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "server_config.h"

#include "../utils/text.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static constexpr int MAX_LINE = 1200;

/// Writes the message "line N: what: detail" into `err`.
///
/// @param err     Receives the message.
/// @param size    Size of `err`, in bytes.
/// @param line    The line number the problem is on.
/// @param what    What is wrong.
/// @param detail  The offending text, or NULL for none.
static void fail(char* err, const size_t size, const unsigned line, const char* what, const char* detail) {
    snprintf(err, size, "line %u: %s%s%s", line, what, detail ? ": " : "", detail ? detail : "");
}

/// Checks a host name or address with optional port: letters, digits and . - : _ only. This also keeps
/// spaces and quotes out, so the value cannot inject extra command-line arguments.
///
/// @param value  The value to check.
/// @return True if it is acceptable.
static bool valid_server(const char* value) {
    const size_t n = strlen(value);
    if (n == 0 || n >= WSMOD_MAX_SERVER) {
        return false;
    }
    for (; *value; value++) {
        if (!isalnum((unsigned char)*value) && !strchr(".-:_", *value)) {
            return false;
        }
    }
    return true;
}

/// Checks a language code: 2 to 8 letters (e.g. "en", "de").
///
/// @param value  The value to check.
/// @return True if it is acceptable.
static bool valid_language(const char* value) {
    const size_t n = strlen(value);
    if (n < 2 || n >= WSMOD_MAX_LANG) {
        return false;
    }
    for (; *value; value++) {
        if (!isalpha((unsigned char)*value)) {
            return false;
        }
    }
    return true;
}

/// Checks a realm data center id: 1 to 4 digits (0 to 9999).
///
/// @param value  The value to check.
/// @return True if it is acceptable.
static bool valid_data_center_id(const char* value) {
    const size_t n = strlen(value);
    if (n == 0 || n >= WSMOD_MAX_DATA_CENTER_ID) {
        return false;
    }
    for (; *value; value++) {
        if (!isdigit((unsigned char)*value)) {
            return false;
        }
    }
    return true;
}

/// Checks that every character is a visible ASCII character or a space.
///
/// @param text  The text to check.
/// @return True if it is.
static bool printable_ascii(const char* text) {
    for (; *text; text++) {
        if ((unsigned char)*text < 0x20 || (unsigned char)*text > 0x7E) {
            return false;
        }
    }
    return true;
}

/// Applies one "key = value" line, validating the value. Unknown keys are errors, which catches typos.
///
/// @param config  The settings to update.
/// @param key     The key.
/// @param value   The value.
/// @param line    The line number, for messages.
/// @param err     Receives a one-line message on failure.
/// @param size    Size of `err`, in bytes.
/// @return False if the key is unknown or the value is invalid.
static bool set_value(WSModServerConfig* config, const char* key, const char* value, unsigned line, char* err,
                      const size_t size) {
    if (!strcmp(key, "server")) {
        if (!valid_server(value)) {
            fail(err, size, line, "bad server (letters, digits and . - : _ only)", value);
            return false;
        }
        strcpy(config->server, value);
    }
    else if (!strcmp(key, "language")) {
        if (!valid_language(value)) {
            fail(err, size, line, "bad language (2-8 letters)", value);
            return false;
        }
        strcpy(config->language, value);
    }
    else if (!strcmp(key, "realm_data_center_id")) {
        if (!valid_data_center_id(value)) {
            fail(err, size, line, "bad realm_data_center_id (1-4 digits)", value);
            return false;
        }
        strcpy(config->realm_data_center_id, value);
    }
    else if (!strcmp(key, "enabled")) {
        if (!strcmp(value, "yes") || !strcmp(value, "true") || !strcmp(value, "1")) {
            config->enabled = true;
        }
        else if (!strcmp(value, "no") || !strcmp(value, "false") || !strcmp(value, "0")) {
            config->enabled = false;
        }
        else {
            fail(err, size, line, "expected yes/no", value);
            return false;
        }
    }
    else if (!strcmp(key, "args")) {
        if (!printable_ascii(value) || strlen(value) >= WSMOD_MAX_ARGS) {
            fail(err, size, line, "bad args", nullptr);
            return false;
        }
        strcpy(config->args, value);
    }
    else {
        fail(err, size, line, "unknown key", key);
        return false;
    }
    return true;
}

/// Starts from the defaults (Bezgelor, en, 9, enabled) and applies each line's key and value on top,
/// validating as it goes.
bool wsmod_server_config_parse(const char* text, WSModServerConfig* out, char* err, const size_t err_size) {
    unsigned line_no = 0;
    const char* p = text;

    memset(out, 0, sizeof *out);
    out->enabled = true;
    strcpy(out->server, WSMOD_DEFAULT_SERVER);
    strcpy(out->language, WSMOD_DEFAULT_LANGUAGE);
    strcpy(out->realm_data_center_id, WSMOD_DEFAULT_REALM_DATA_CENTER_ID);
    err[0] = '\0';

    while (*p) {
        char line[MAX_LINE];
        const size_t n = strcspn(p, "\n");
        line_no++;
        if (n >= sizeof line) {
            fail(err, err_size, line_no, "line too long", nullptr);
            return false;
        }
        memcpy(line, p, n);
        line[n] = '\0';
        p += n + (p[n] == '\n');

        wsmod_text_strip_comment(line);
        char* s = wsmod_text_trim(line);
        if (*s == '\0') {
            continue;
        }

        char* eq = strchr(s, '=');
        if (!eq) {
            fail(err, err_size, line_no, "expected key = value", s);
            return false;
        }
        *eq = '\0';
        if (!set_value(out, wsmod_text_trim(s), wsmod_text_trim(eq + 1), line_no, err, err_size)) {
            return false;
        }
    }
    return true;
}

/// Returns `args` verbatim if it is set; otherwise builds the standard /auth ... /realmDataCenterId form from
/// the server, language and realm id.
bool wsmod_server_config_args(const WSModServerConfig* config, char* out, const size_t out_size) {
    int n;
    if (config->args[0] != '\0') {
        n = snprintf(out, out_size, "%s", config->args);
    }
    else {
        n = snprintf(out, out_size,
                     "/auth %s /authNc %s /lang %s /patcher %s /SettingsKey WildStar /realmDataCenterId %s",
                     config->server, config->server, config->language, config->server,
                     config->realm_data_center_id
        );
    }
    return n > 0 && (size_t)n < out_size;
}

/// Builds the default file text from the same default constants the parser uses; a test checks that it
/// parses back to them.
const char* wsmod_server_config_default_text() {
    return
        "# WildStar Custom Server\n"
        "#\n"
        "# Which server this client connects to. The loader creates this file the first time the game\n"
        "# starts and reads it on every start. Change the values to use your own server.\n"
        "\n"
        "server = " WSMOD_DEFAULT_SERVER
        "\n"
        "language = " WSMOD_DEFAULT_LANGUAGE
        "\n"
        "realm_data_center_id = " WSMOD_DEFAULT_REALM_DATA_CENTER_ID
        "\n"
        "# optional: stop supplying the arguments above (normal command-line arguments still work)\n"
        "# enabled = no\n"
        "\n"
        "# optional: replace the generated client arguments completely\n"
        "# args = /auth example.org /authNc example.org /lang en /patcher example.org /SettingsKey WildStar /realmDataCenterId 9\n";
}
