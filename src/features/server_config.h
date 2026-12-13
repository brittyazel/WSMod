// server_config - the "WildStar Custom Server" setting (wsmod/server.ini). Pure C (host-testable).
//
// The loader creates this file on first start with the defaults below (the Bezgelor server) and
// reads it on every start. Edit it to use another server:
//
//     server = bezgelor.com
//     language = en
//     realm_data_center_id = 9
//     enabled = yes                 # no: start the client with its original command line
//     args = /auth x /authNc x      # optional: use this argument string verbatim instead
//
// Unset keys keep the defaults, so an empty file means "Bezgelor". The generated client arguments
// are the ones the Bezgelor Linux docs give:
//   /auth S /authNc S /lang L /patcher S /SettingsKey WildStar /realmDataCenterId N
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SERVER_CONFIG_H
#define WSMOD_SERVER_CONFIG_H

#include <stddef.h>

/// The server used when server.ini does not name one.
#define WSMOD_DEFAULT_SERVER   "bezgelor.com"
/// The language used when server.ini does not name one.
#define WSMOD_DEFAULT_LANGUAGE "en"
/// The realm data center used when server.ini does not name one.
#define WSMOD_DEFAULT_REALM_DATA_CENTER_ID "9"

/// Longest server name, including the terminator.
constexpr int WSMOD_MAX_SERVER = 254;
/// Longest language code, including the terminator.
constexpr int WSMOD_MAX_LANG = 9;
/// Longest data center id, including the terminator (4 digits, so 0 to 9999).
constexpr int WSMOD_MAX_DATA_CENTER_ID = 5;
/// Longest client argument string, including the terminator.
constexpr int WSMOD_MAX_ARGS = 1024;

/// The settings read from server.ini.
typedef struct {
    bool enabled; ///< False if server.ini says enabled = no.
    char server[WSMOD_MAX_SERVER]; ///< The server's host name.
    char language[WSMOD_MAX_LANG]; ///< The client language code.
    char realm_data_center_id[WSMOD_MAX_DATA_CENTER_ID]; ///< The realm data center id.
    char args[WSMOD_MAX_ARGS]; ///< Full argument string; empty = generate from the fields above.
} WSModServerConfig;

/// Call to get the text for a new server.ini. It parses back to the defaults.
///
/// @return A static string; never NULL.
[[nodiscard]] const char* wsmod_server_config_default_text();

/// Call with the text of server.ini to get the settings. Unset keys keep their defaults, so an empty file means
/// the default server; a mistake returns false with a one-line reason.
///
/// @param text      NUL-terminated file text.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message if parsing fails.
/// @param err_size  Size of `err`, in bytes.
/// @return False if the file has a mistake.
[[nodiscard]] bool wsmod_server_config_parse(const char* text, WSModServerConfig* out, char* err, size_t err_size);

/// Call to get the argument string to start the client with. It fails only if the result does not fit.
///
/// @param config    The settings.
/// @param out       Receives the argument string.
/// @param out_size  Size of `out`, in bytes.
/// @return False if it does not fit.
[[nodiscard]] bool wsmod_server_config_args(const WSModServerConfig* config, char* out, size_t out_size);

#endif
