// options - the custom_server feature's settings: the [custom_server] section of wsmod/settings.ini (the
// "WildStar Custom Server" setting). Pure C (host-testable).
//
// The loader creates settings.ini on first start with the defaults below (the Bezgelor server) and reads it on
// every start. Edit the section to use another server:
//
//     [custom_server]
//     auth = bezgelor.com           # /auth: the login server
//     auth_nc = bezgelor.com        # /authNc: the NCSoft login server
//     patcher = bezgelor.com        # /patcher
//     language = en                 # /lang
//     settings_key = WildStar       # /SettingsKey
//     realm_data_center_id = 9      # /realmDataCenterId
//     supply_arguments = yes        # no: supply nothing (args_fixer still removes the program name)
//     args = /auth x /authNc x      # optional: use this argument string verbatim instead
//
// Unset keys keep the defaults, so an empty section means "Bezgelor". (`enabled = no` is different: it
// switches the whole feature off, which every feature supports, and is handled before this code runs.) The
// generated client arguments are the ones the Bezgelor Linux docs give:
//   /auth A /authNc N /lang L /patcher P /SettingsKey K /realmDataCenterId I
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CUSTOM_SERVER_OPTIONS_H
#define WSMOD_CUSTOM_SERVER_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>

/// The server used when settings.ini does not name one.
#define WSMOD_CUSTOM_SERVER_DEFAULT_SERVER   "bezgelor.com"
/// The language used when settings.ini does not name one.
#define WSMOD_CUSTOM_SERVER_DEFAULT_LANGUAGE "en"
/// The realm data center used when settings.ini does not name one.
#define WSMOD_CUSTOM_SERVER_DEFAULT_REALM_DATA_CENTER_ID "9"
/// The settings key used when settings.ini does not name one.
#define WSMOD_CUSTOM_SERVER_DEFAULT_SETTINGS_KEY "WildStar"

/// Longest server name, including the terminator.
constexpr int WSMOD_CUSTOM_SERVER_MAX_SERVER = 254;
/// Longest language code, including the terminator.
constexpr int WSMOD_CUSTOM_SERVER_MAX_LANG = 9;
/// Longest settings key, including the terminator.
constexpr int WSMOD_CUSTOM_SERVER_MAX_SETTINGS_KEY = 32;
/// Longest data center id, including the terminator (4 digits, so 0 to 9999).
constexpr int WSMOD_CUSTOM_SERVER_MAX_DATA_CENTER_ID = 5;
/// Longest client argument string, including the terminator.
constexpr int WSMOD_CUSTOM_SERVER_MAX_ARGS = 1024;

/// The keys of the [custom_server] section, ending with a nullptr.
extern const char* const WSMOD_CUSTOM_SERVER_KEYS[];

/// The settings read from the [custom_server] section.
typedef struct {
    bool supply_arguments; ///< False if the section says supply_arguments = no.
    char auth[WSMOD_CUSTOM_SERVER_MAX_SERVER]; ///< The /auth host.
    char auth_nc[WSMOD_CUSTOM_SERVER_MAX_SERVER]; ///< The /authNc host.
    char patcher[WSMOD_CUSTOM_SERVER_MAX_SERVER]; ///< The /patcher host.
    char settings_key[WSMOD_CUSTOM_SERVER_MAX_SETTINGS_KEY]; ///< The /SettingsKey value.
    char language[WSMOD_CUSTOM_SERVER_MAX_LANG]; ///< The client language code.
    char realm_data_center_id[WSMOD_CUSTOM_SERVER_MAX_DATA_CENTER_ID]; ///< The realm data center id.
    char args[WSMOD_CUSTOM_SERVER_MAX_ARGS]; ///< Full argument string; empty = generate from the fields above.
} WSModCustomServerOptions;

/// The comment written above the [custom_server] line in a new settings.ini.
#define WSMOD_CUSTOM_SERVER_DESCRIPTION \
    "# The arguments the client is started with when it was given none (the Bezgelor defaults). Each key sets\n" \
    "# one argument, so the servers can differ: the login host (/auth), the NCSoft login host (/authNc),\n" \
    "# the patcher host (/patcher), the language (/lang), the settings key (/SettingsKey) and the realm\n" \
    "# data center (/realmDataCenterId).\n"

/// The text of the [custom_server] section for a new settings.ini, without the [custom_server] line. It reads back
/// as the defaults above; a test checks that.
#define WSMOD_CUSTOM_SERVER_DEFAULT_SETTINGS \
    "auth = " WSMOD_CUSTOM_SERVER_DEFAULT_SERVER "\n" \
    "auth_nc = " WSMOD_CUSTOM_SERVER_DEFAULT_SERVER "\n" \
    "patcher = " WSMOD_CUSTOM_SERVER_DEFAULT_SERVER "\n" \
    "language = " WSMOD_CUSTOM_SERVER_DEFAULT_LANGUAGE "\n" \
    "settings_key = " WSMOD_CUSTOM_SERVER_DEFAULT_SETTINGS_KEY "\n" \
    "realm_data_center_id = " WSMOD_CUSTOM_SERVER_DEFAULT_REALM_DATA_CENTER_ID "\n" \
    "# no = stop supplying the arguments above (normal command-line arguments still work)\n" \
    "supply_arguments = yes\n" \
    "# the whole client argument string to use instead of the one made from the keys above, e.g.\n" \
    "# /auth example.org /authNc example.org /lang en /patcher example.org /SettingsKey WildStar " \
    "/realmDataCenterId 9\n" \
    "# (empty: made from the keys above)\n" \
    "args =\n"

/// Call with the feature's section to get the settings. Unset keys keep their defaults, so an empty section
/// means the default server; an unknown key or a bad value returns false with a one-line reason naming the line.
///
/// @param section   The [custom_server] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message if reading fails.
/// @param err_size  Size of `err`, in bytes.
/// @return False if the section has a mistake.
[[nodiscard]] bool wsmod_custom_server_options_read(const WSModIniSection* section, WSModCustomServerOptions* out,
                                                    char* err, size_t err_size);

/// Call to get the argument string to start the client with. It fails only if the result does not fit.
///
/// @param config    The settings.
/// @param out       Receives the argument string.
/// @param out_size  Size of `out`, in bytes.
/// @return False if it does not fit.
[[nodiscard]] bool wsmod_custom_server_args(const WSModCustomServerOptions* config, char* out, size_t out_size);

#endif
