// server_config - the "WildStar Custom Server" settings: the [custom_server] section of wsmod/settings.ini.
// Pure C (host-testable).
//
// The loader creates settings.ini on first start with the defaults below (the Bezgelor server) and reads it on
// every start. Edit the section to use another server:
//
//     [custom_server]
//     server = bezgelor.com
//     language = en
//     realm_data_center_id = 9
//     supply_arguments = no         # no: supply nothing (args_fixer still removes the program name)
//     args = /auth x /authNc x      # optional: use this argument string verbatim instead
//
// Unset keys keep the defaults, so an empty section means "Bezgelor". (`enabled = no` is different: it
// switches the whole feature off, which every feature supports, and is handled before this code runs.) The
// generated client arguments are the ones the Bezgelor Linux docs give:
//   /auth S /authNc S /lang L /patcher S /SettingsKey WildStar /realmDataCenterId N
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SERVER_CONFIG_H
#define WSMOD_SERVER_CONFIG_H

#include "../../utils/ini.h"

#include <stddef.h>

/// The server used when settings.ini does not name one.
#define WSMOD_DEFAULT_SERVER   "bezgelor.com"
/// The language used when settings.ini does not name one.
#define WSMOD_DEFAULT_LANGUAGE "en"
/// The realm data center used when settings.ini does not name one.
#define WSMOD_DEFAULT_REALM_DATA_CENTER_ID "9"

/// Longest server name, including the terminator.
constexpr int WSMOD_MAX_SERVER = 254;
/// Longest language code, including the terminator.
constexpr int WSMOD_MAX_LANG = 9;
/// Longest data center id, including the terminator (4 digits, so 0 to 9999).
constexpr int WSMOD_MAX_DATA_CENTER_ID = 5;
/// Longest client argument string, including the terminator.
constexpr int WSMOD_MAX_ARGS = 1024;

/// The keys of the [custom_server] section, ending with a NULL.
extern const char* const WSMOD_SERVER_CONFIG_KEYS[];

/// The settings read from the [custom_server] section.
typedef struct {
    bool supply_arguments; ///< False if the section says supply_arguments = no.
    char server[WSMOD_MAX_SERVER]; ///< The server's host name.
    char language[WSMOD_MAX_LANG]; ///< The client language code.
    char realm_data_center_id[WSMOD_MAX_DATA_CENTER_ID]; ///< The realm data center id.
    char args[WSMOD_MAX_ARGS]; ///< Full argument string; empty = generate from the fields above.
} WSModServerConfig;

/// The text of the [custom_server] section for a new settings.ini, without the [custom_server] line. It reads back
/// as the defaults above; a test checks that.
#define WSMOD_SERVER_CONFIG_DEFAULT_SETTINGS \
    "# Which server this client connects to. Change the values to use your own server.\n" \
    "server = " WSMOD_DEFAULT_SERVER "\n" \
    "language = " WSMOD_DEFAULT_LANGUAGE "\n" \
    "realm_data_center_id = " WSMOD_DEFAULT_REALM_DATA_CENTER_ID "\n" \
    "# optional: switch this feature off completely (normal arguments then get no special handling)\n" \
    "# enabled = no\n" \
    "# optional: stop supplying the arguments above (normal command-line arguments still work)\n" \
    "# supply_arguments = no\n" \
    "# optional: replace the generated client arguments completely\n" \
    "# args = /auth example.org /authNc example.org /lang en /patcher example.org " \
    "/SettingsKey WildStar /realmDataCenterId 9\n"

/// Call with the feature's section to get the settings. Unset keys keep their defaults, so an empty section
/// means the default server; an unknown key or a bad value returns false with a one-line reason naming the line.
///
/// @param section   The [custom_server] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message if reading fails.
/// @param err_size  Size of `err`, in bytes.
/// @return False if the section has a mistake.
[[nodiscard]] bool wsmod_server_config_from_section(const WSModIniSection* section, WSModServerConfig* out, char* err,
                                                    size_t err_size);

/// Call to get the argument string to start the client with. It fails only if the result does not fit.
///
/// @param config    The settings.
/// @param out       Receives the argument string.
/// @param out_size  Size of `out`, in bytes.
/// @return False if it does not fit.
[[nodiscard]] bool wsmod_server_config_args(const WSModServerConfig* config, char* out, size_t out_size);

#endif
