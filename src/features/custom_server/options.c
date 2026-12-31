// options.c - reading the [custom_server] section (see options.h)
//
// Reading and validating the [custom_server] section of wsmod/settings.ini (Bezgelor by default), the section's
// default text, and the client argument string. Pure C, unit-tested on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <ctype.h>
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

/// Checks a host name or address with optional port: letters, digits, and . - : _ only. This also keeps
/// spaces and quotes out, so the value cannot inject extra command-line arguments.
///
/// @param value  The value to check.
/// @return True if it is acceptable.
static bool valid_server(const char* value) {
    const size_t length = strlen(value);
    if (length == 0 || length >= WSMOD_CUSTOM_SERVER_MAX_SERVER) {
        return false;
    }
    for (; *value; value++) {
        if (!isalnum((unsigned char)*value) && !strchr(".-:_", *value)) {
            return false;
        }
    }
    return true;
}

/// Checks a server that may be left empty.
///
/// @param value  The value to check.
/// @return True if it is acceptable.
static bool valid_server_or_empty(const char* value) {
    return value[0] == '\0' || valid_server(value);
}

/// Checks a web address: empty, WSMOD_CUSTOM_SERVER_NONE, or one that starts as it has to, names something behind that
/// and has only what can stand in one.
///
/// @param value   The value to check.
/// @param scheme  How it has to start, e.g. "http://".
/// @return True if it is acceptable.
static bool valid_address_with(const char* value, const char* scheme) {
    if (value[0] == '\0' || strcmp(value, WSMOD_CUSTOM_SERVER_NONE) == 0) {
        return true;
    }
    const size_t scheme_length = strlen(scheme);
    if (strlen(value) >= WSMOD_CUSTOM_SERVER_MAX_ADDRESS || strncmp(value, scheme, scheme_length) != 0 ||
        !isalnum((unsigned char)value[scheme_length])) {
        return false;
    }
    for (; *value; value++) {
        if ((unsigned char)*value <= 0x20 || (unsigned char)*value > 0x7E || *value == '"') {
            return false;
        }
    }
    return true;
}

/// Checks an address the game itself asks: it does so without encryption, whatever the address says.
///
/// @param value  The value to check.
/// @return True if it is acceptable.
static bool valid_game_address(const char* value) {
    return valid_address_with(value, "http://");
}

/// Checks an address the browser opens.
///
/// @param value  The value to check.
/// @return True if it is acceptable.
static bool valid_browser_address(const char* value) {
    return valid_address_with(value, "http://") || valid_address_with(value, "https://");
}

/// Checks a settings folder: 1 to 31 letters, digits, and underscores.
///
/// @param value  The value to check.
/// @return True if it is acceptable.
static bool valid_settings_folder(const char* value) {
    const size_t length = strlen(value);
    if (length == 0 || length >= WSMOD_CUSTOM_SERVER_MAX_SETTINGS_FOLDER) {
        return false;
    }
    for (; *value; value++) {
        if (!isalnum((unsigned char)*value) && *value != '_') {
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
    const size_t length = strlen(value);
    if (length < 2 || length >= WSMOD_CUSTOM_SERVER_MAX_LANG) {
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
    const size_t length = strlen(value);
    if (length == 0 || length >= WSMOD_CUSTOM_SERVER_MAX_DATA_CENTER_ID) {
        return false;
    }
    for (; *value; value++) {
        if (!isdigit((unsigned char)*value)) {
            return false;
        }
    }
    return true;
}

/// Checks an argument string: visible ASCII characters and spaces only, and short enough to fit.
///
/// @param text  The text to check.
/// @return True if it is acceptable.
static bool valid_args(const char* text) {
    if (strlen(text) >= WSMOD_CUSTOM_SERVER_MAX_ARGS) {
        return false;
    }
    for (; *text; text++) {
        if ((unsigned char)*text < 0x20 || (unsigned char)*text > 0x7E) {
            return false;
        }
    }
    return true;
}

const char* const WSMOD_CUSTOM_SERVER_KEYS[] = {
        "auth", "auth_nc", "patcher", "banners", "crash_reports", "website", "language", "settings_folder",
        "realm_data_center_id", "custom_args", "debug_dump_errors", nullptr
    };

/// Reads one key, if set, into `dest` after checking it.
///
/// @param section   The section to read.
/// @param key       The key.
/// @param valid     The check for the value.
/// @param problem   What to say when the value fails the check.
/// @param dest      Receives the value (the caller has made sure it fits, as `valid` also checks the length).
/// @param err       Receives a one-line message on failure.
/// @param err_size  Size of `err`, in bytes.
/// @return False if the key is set to an invalid value.
static bool read_checked(const WSModIniSection* section, const char* key, bool (*valid)(const char*),
                         const char* problem, char* dest, char* err, const size_t err_size) {
    unsigned line = 0;
    const char* value = wsmod_ini_section_get(section, key, &line);
    if (!value) {
        return true;
    }
    if (!valid(value)) {
        fail(err, err_size, line, problem, value);
        return false;
    }
    strcpy(dest, value);
    return true;
}

/// Starts from the defaults (Bezgelor, en, 9) and applies each key that is set on top, validating as it
/// goes; the two other servers are `auth` where they are left empty. An unknown key is an error, which catches typos.
bool wsmod_custom_server_options_read(const WSModIniSection* section, WSModCustomServerOptions* out, char* err,
                                      const size_t err_size) {
    memset(out, 0, sizeof *out);
    strcpy(out->auth, WSMOD_CUSTOM_SERVER_DEFAULT_SERVER);
    strcpy(out->settings_folder, WSMOD_CUSTOM_SERVER_DEFAULT_SETTINGS_FOLDER);
    strcpy(out->language, WSMOD_CUSTOM_SERVER_DEFAULT_LANGUAGE);
    strcpy(out->realm_data_center_id, WSMOD_CUSTOM_SERVER_DEFAULT_REALM_DATA_CENTER_ID);
    err[0] = '\0';

    unsigned line = 0;
    const char* unknown = wsmod_ini_section_unknown_key(section, WSMOD_CUSTOM_SERVER_KEYS, &line);
    if (unknown) {
        fail(err, err_size, line, "unknown key", unknown);
        return false;
    }

    if (!read_checked(section, "auth", valid_server, "bad auth (letters, digits, and . - : _ only)", out->auth, err,
                      err_size) ||
        !read_checked(section, "auth_nc", valid_server_or_empty, "bad auth_nc (letters, digits, and . - : _ only)",
                      out->auth_nc, err, err_size) ||
        !read_checked(section, "patcher", valid_server_or_empty, "bad patcher (letters, digits, and . - : _ only)",
                      out->patcher, err, err_size) ||
        !read_checked(section, "banners", valid_game_address, "bad banners (http://..., none, or empty)", out->banners,
                      err, err_size) ||
        !read_checked(section, "crash_reports", valid_game_address, "bad crash_reports (http://..., none, or empty)",
                      out->crash_reports, err, err_size) ||
        !read_checked(section, "website", valid_browser_address,
                      "bad website (http://..., https://..., none, or empty)", out->website, err, err_size) ||
        !read_checked(section, "settings_folder", valid_settings_folder, "bad settings_folder (letters, digits, _)",
                      out->settings_folder, err, err_size) ||
        !read_checked(section, "language", valid_language, "bad language (2-8 letters)", out->language, err,
                      err_size) ||
        !read_checked(section, "realm_data_center_id", valid_data_center_id, "bad realm_data_center_id (1-4 digits)",
                      out->realm_data_center_id, err, err_size) ||
        !read_checked(section, "custom_args", valid_args, "bad custom_args (printable ASCII only)", out->custom_args,
                      err, err_size)) {
        return false;
    }
    // the server does not depend on it: a mistake in it leaves it off, and only the message says so
    (void)wsmod_ini_section_flag(section, "debug_dump_errors", &out->debug_dump_errors, err, err_size);
    if (out->auth_nc[0] == '\0') {
        strcpy(out->auth_nc, out->auth);
    }
    if (out->patcher[0] == '\0') {
        strcpy(out->patcher, out->auth);
    }
    return true;
}

/// The standard /auth ... /realmDataCenterId form.
bool wsmod_custom_server_args(const WSModCustomServerOptions* config, char* out, const size_t out_size) {
    const int written = snprintf(out, out_size,
                                 "/auth %s /authNc %s /lang %s /patcher %s /SettingsKey %s /realmDataCenterId %s",
                                 config->auth, config->auth_nc, config->language, config->patcher,
                                 config->settings_folder, config->realm_data_center_id);
    return written > 0 && (size_t)written < out_size;
}
