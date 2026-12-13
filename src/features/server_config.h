// server_config - the "WildStar Custom Server" setting (wsmod/server.ini). Pure C (host-testable).
//
// The loader creates this file on first start with the defaults below (the Bezgelor server) and
// reads it on every start. Edit it to use another server:
//
//     server               = bezgelor.com
//     language             = en     # default en
//     realm_data_center_id = 9      # default 9
//     enabled              = yes    # no: start the client with its original command line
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

#define WSMOD_DEFAULT_SERVER   "bezgelor.com"
#define WSMOD_DEFAULT_LANGUAGE "en"
constexpr int WSMOD_DEFAULT_REALM_DATA_CENTER_ID = 9;

constexpr int WSMOD_MAX_SERVER = 254;
constexpr int WSMOD_MAX_LANG = 9;
constexpr int WSMOD_MAX_ARGS = 1024;

typedef struct {
    bool enabled;
    char server[WSMOD_MAX_SERVER];
    char language[WSMOD_MAX_LANG];
    unsigned realm_data_center_id;
    char args[WSMOD_MAX_ARGS]; // empty = generate from the fields above
} WSModServerConfig;

// The text of the file the loader creates on first start. It parses to the defaults.
[[nodiscard]] const char* wsmod_server_config_default_text();

// Parses `text` on top of the defaults; on failure returns false with a one-line message in `err`.
[[nodiscard]] bool wsmod_server_config_parse(const char* text, WSModServerConfig* out, char* err, size_t err_size);

// Writes the client argument string. False if it does not fit in `out`.
[[nodiscard]] bool wsmod_server_config_args(const WSModServerConfig* config, char* out, size_t out_size);

#endif
