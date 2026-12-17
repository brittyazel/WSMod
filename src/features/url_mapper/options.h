// options - the url_mapper feature's settings: the [url_mapper] section of wsmod/settings.ini. Pure C (host-testable).
//
// The keys, the rules a new settings.ini gets (the Bezgelor addresses), and reading the section into rules. An empty
// section has no rules: the defaults are the lines written into the file, not values used when a key is unset.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_URL_MAPPER_OPTIONS_H
#define WSMOD_URL_MAPPER_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>

/// How many rules the section can hold: replace, replace_2 ... replace_12.
#define WSMOD_URL_MAPPER_MAX_RULES 12
/// Longest old or new text, including the terminator (the longest address in the game's table is 175 characters).
#define WSMOD_URL_MAPPER_MAX_RULE_TEXT 256

/// The keys of the [url_mapper] section, ending with a nullptr.
extern const char* const WSMOD_URL_MAPPER_KEYS[];

/// One replacement: the exact text to look for, and what to put there instead (never longer).
typedef struct {
    char from[WSMOD_URL_MAPPER_MAX_RULE_TEXT];
    char to[WSMOD_URL_MAPPER_MAX_RULE_TEXT];
} WSModUrlMapperRule;

/// The settings read from the [url_mapper] section.
typedef struct {
    int rule_count; ///< How many of `rules` are set, in the order of their keys.
    WSModUrlMapperRule rules[WSMOD_URL_MAPPER_MAX_RULES];
} WSModUrlMapperOptions;

/// The comment written above the [url_mapper] line in a new settings.ini.
#define WSMOD_URL_MAPPER_DESCRIPTION \
    "# The client takes its web addresses from its RealmDataCenter table and from its own image, and the\n" \
    "# ones it ships with belong to a service that no longer exists. These rules point them at Bezgelor.\n" \
    "# Up to twelve rules: replace, replace_2 ... replace_12, each \"old text -> new text\". The old text has to\n" \
    "# match a whole string exactly, and the new text can be shorter but not longer.\n"

/// The text of the [url_mapper] section for a new settings.ini, without the [url_mapper] line: the rules that point
/// the game at Bezgelor.
#define WSMOD_URL_MAPPER_DEFAULT_SETTINGS \
    "# the store banner host (the dead host that also made the game hang on exit)\n" \
    "replace = http://static.wildstar-online.com/banners/ -> http://bezgelor.com/banners/\n" \
    "# where crash reports are sent (a placeholder: the real address is still to be agreed with Bezgelor)\n" \
    "replace_2 = http://crash.na.wildstar-online.com/errors.php -> http://bezgelor.com/errors.php\n" \
    "# the login and gateway hosts in the realm data center table\n" \
    "replace_3 = auth.na.wildstar-online.com -> bezgelor.com\n" \
    "replace_4 = cligate.ncsoft.com -> bezgelor.com\n" \
    "# the patcher host the game uses when it is not given /patcher\n" \
    "replace_5 = wildstar.patcher.ncsoft.com -> bezgelor.com\n" \
    "# the shop and sign-in links the game opens in a browser (placeholder pages, still to be agreed with Bezgelor)\n" \
    "replace_6 = https://login.wildstar-online.com/game/sso?authn_token={AUTHNTOKEN}&return_url=https%3A%2F%2Fshop.wildstar-online.com%2Fproduct%2Fprotobucks -> https://bezgelor.com/shop/protobucks\n" \
    "replace_7 = https://shop.wildstar-online.com/product/signatureMembership -> https://bezgelor.com/shop/membership\n" \
    "replace_8 = https://login.wildstar-online.com/game/sso?authn_token={AUTHNTOKEN}&return_url=https%3A%2F%2Fpurchase.ncsoft.com%2Fsteam%2Fsubscription%3FsteamId%3D{STEAMID}%26game%3Dwildstar -> https://bezgelor.com/shop/subscription\n" \
    "replace_9 = https://login.wildstar-online.com/game/sso?authn_token={AUTHNTOKEN}&return_url=https%3A%2F%2Fpurchase.ncsoft.com%2Fsteam%2Fprotobucks%3FsteamId%3D{STEAMID}%26game%3Dwildstar -> https://bezgelor.com/shop/protobucks\n" \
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

#endif
