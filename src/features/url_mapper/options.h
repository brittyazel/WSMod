// options - the url_mapper feature's settings: the [url_mapper] section of wsmod/settings.ini. Pure C (host-testable).
//
// The keys, the rules a new settings.ini gets (the server's addresses), and reading the section into rules. An empty
// section has no rules: the defaults are the lines written into the file, not values used when a key is unset.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_URL_MAPPER_OPTIONS_H
#define WSMOD_URL_MAPPER_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>
#include <wchar.h>

/// How many rules the section can hold: replace, replace_2 ... replace_12.
#define WSMOD_URL_MAPPER_MAX_RULES 12
/// Longest old or new text, including the terminator (the longest address in the game's table is 175 characters).
#define WSMOD_URL_MAPPER_MAX_RULE_TEXT 256

/// The keys of the [url_mapper] section, ending with a nullptr.
extern const char* const WSMOD_URL_MAPPER_KEYS[];

/// Stands for the server in a rule's new text, and is put there where the server's name does not fit or there is none:
/// the player's own computer, so that nothing goes to a place that was not meant.
#define WSMOD_URL_MAPPER_SERVER "{server}"
#define WSMOD_URL_MAPPER_NOWHERE "127.0.0.1"

/// One replacement: the exact text to look for, and what to put there instead (never longer).
typedef struct {
    char from[WSMOD_URL_MAPPER_MAX_RULE_TEXT];
    char to[WSMOD_URL_MAPPER_MAX_RULE_TEXT]; ///< With WSMOD_URL_MAPPER_SERVER in it until wsmod_url_mapper_fill.
} WSModUrlMapperRule;

/// The settings read from the [url_mapper] section.
typedef struct {
    int rule_count; ///< How many of `rules` are set, in the order of their keys.
    WSModUrlMapperRule rules[WSMOD_URL_MAPPER_MAX_RULES];
} WSModUrlMapperOptions;

/// The comment written above the [url_mapper] line in a new settings.ini.
#define WSMOD_URL_MAPPER_DESCRIPTION \
    "# You need not change anything here: your server is set in [custom_server], and these rules follow it. The\n" \
    "# game has web addresses of its own, in its RealmDataCenter table and its program, of a service that no longer\n" \
    "# exists. While they led nowhere the game hung for a minute or two when it was closed. {server} is the server\n" \
    "# the game is started with, without its port; where its name is too long to fit it is 127.0.0.1, your own\n" \
    "# computer, so that nothing is sent anywhere.\n" \
    "# Up to twelve rules: replace, replace_2 ... replace_12, each \"old text -> new text\". The old text has to\n" \
    "# match a whole string exactly, and the new text can be shorter but not longer.\n"

/// The text of the [url_mapper] section for a new settings.ini, without the [url_mapper] line: the rules that point
/// the game at the player's server.
#define WSMOD_URL_MAPPER_DEFAULT_SETTINGS \
    "# the store's banners, which the login screen asks for\n" \
    "replace = http://static.wildstar-online.com/banners/ -> http://{server}/banners/\n" \
    "# where the game sends its crash reports, unencrypted: your Windows user name, the computer's name, the\n" \
    "# command line (with a /password given there), a dump of the game's memory and its log. To send none, put\n" \
    "# http://127.0.0.1/errors.php there\n" \
    "replace_2 = http://crash.na.wildstar-online.com/errors.php -> http://{server}/errors.php\n" \
    "# the rest are placeholders, so that no old address is left: servers have nothing there so far. The login and\n" \
    "# gateway hosts, which the arguments of [custom_server] come before\n" \
    "replace_3 = auth.na.wildstar-online.com -> {server}\n" \
    "replace_4 = cligate.ncsoft.com -> {server}\n" \
    "# the patcher host, for a game that is not given /patcher\n" \
    "replace_5 = wildstar.patcher.ncsoft.com -> {server}\n" \
    "# the shop and sign-in links\n" \
    "replace_6 = https://login.wildstar-online.com/game/sso?authn_token={AUTHNTOKEN}&return_url=https%3A%2F%2Fshop.wildstar-online.com%2Fproduct%2Fprotobucks -> https://{server}/shop/protobucks\n" \
    "replace_7 = https://shop.wildstar-online.com/product/signatureMembership -> https://{server}/shop/membership\n" \
    "replace_8 = https://login.wildstar-online.com/game/sso?authn_token={AUTHNTOKEN}&return_url=https%3A%2F%2Fpurchase.ncsoft.com%2Fsteam%2Fsubscription%3FsteamId%3D{STEAMID}%26game%3Dwildstar -> https://{server}/shop/subscription\n" \
    "replace_9 = https://login.wildstar-online.com/game/sso?authn_token={AUTHNTOKEN}&return_url=https%3A%2F%2Fpurchase.ncsoft.com%2Fsteam%2Fprotobucks%3FsteamId%3D{STEAMID}%26game%3Dwildstar -> https://{server}/shop/protobucks\n" \
    "# rules of your own (empty: none)\n" \
    "replace_10 =\n" \
    "replace_11 =\n" \
    "replace_12 =\n"

/// Call with the feature's section to get its rules, each "old text -> new text"; an empty one is no rule.
///
/// @param section   The [url_mapper] section.
/// @param out       Receives the rules.
/// @param err       Receives a one-line message naming the line if a rule is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a rule is malformed or its new text is longer than its old text: log `err` and leave the
///         game as it was.
[[nodiscard]] bool wsmod_url_mapper_options_read(const WSModIniSection* section, WSModUrlMapperOptions* out,
                                                 char* err, size_t err_size);

/// Call to find the server in the command line the game is started with: what follows /auth, without a port.
///
/// @param line      The command line.
/// @param out       Receives the name or address.
/// @param out_size  Size of `out`, in bytes; at least 1.
/// @return False if there is none that can stand in an address: `out` is empty.
bool wsmod_url_mapper_server(const wchar_t* line, char* out, size_t out_size);

/// Call after reading to put the server into the rules' new texts.
///
/// @param options  The rules; changed.
/// @param server   The server's name or address; empty for none.
/// @return How many rules lead to WSMOD_URL_MAPPER_NOWHERE, as the name does not fit or there is none.
int wsmod_url_mapper_fill(WSModUrlMapperOptions* options, const char* server);

#endif
