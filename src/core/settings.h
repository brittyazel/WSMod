// settings - wsmod/settings.ini, the features' settings, and wsmod/diagnostics.ini, what only finding out how the game
// works or debugging needs
//
// settings.ini has one [section] per feature a player may change, in groups (server, graphics, ...) that each start
// with a banner. diagnostics.ini has one per diagnostic feature (the DIAGNOSTICS group), then one per other feature
// that has debugging keys (WSModFeature.diagnostics_settings), holding those. Each is created on the first start from
// the features' defaults and never overwritten, so a user's edits are kept; a feature that is missing from them, for
// example one added by a later version, simply uses its defaults. A feature's section is looked up in diagnostics.ini
// first, then in settings.ini, so either file may hold any key (a settings.ini made before diagnostics.ini existed
// still has the diagnostics and the debugging keys, and they still work).
//
// A file that exists but cannot be read, or has a mistake, is rejected as a whole and logged, and every
// feature is then handed an unusable section: most carry on with their defaults, but a feature for which that
// would be unsafe (the custom server) checks wsmod_ini_section_usable and does nothing.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SETTINGS_H
#define WSMOD_SETTINGS_H

#include "feature.h"

#include <stddef.h>

/// A group of features whose sections go together into a new settings.ini, under a banner.
typedef struct {
    /// The banner written above the group's sections: lines that each start with "#" and end with a newline.
    const char* banner;
    /// The group's features, in the order their sections are written.
    const WSModFeature* const* features;
    /// How many features.
    size_t count;
} WSModSettingsGroup;

/// The line drawn above and below each group's banner text.
#define WSMOD_SETTINGS_RULE \
        "# ================================================================================================\n"

/// Builds a WSModSettingsGroup initializer from a static array of features and its banner text (lines that each
/// start with "# " and end with a newline), which goes between two rules.
#define WSMOD_SETTINGS_GROUP(list, text) \
        {.banner = WSMOD_SETTINGS_RULE text WSMOD_SETTINGS_RULE, .features = (list), \
         .count = sizeof(list) / sizeof((list)[0])}

/// Call once at startup, before any feature runs: read settings.ini and diagnostics.ini (creating each with the
/// features' defaults if it is missing), parse them, and warn about unknown sections and keys. Every outcome is
/// logged and the game is never failed.
///
/// @param groups       The features of settings.ini, in groups, in the order their sections go into a new file.
/// @param count        How many groups.
/// @param diagnostics  The diagnostic features, whose sections go into a new diagnostics.ini, before the debugging
///                     keys of the features in `groups`.
void wsmod_settings_load(const WSModSettingsGroup* groups, size_t count, const WSModSettingsGroup* diagnostics);

/// Call to learn why settings.ini cannot be used, for telling the player.
///
/// @return One line, with the number of the line that is wrong if one is; nullptr if the file can be used.
[[nodiscard]] const char* wsmod_settings_problem();

/// Call to get one feature's section, after wsmod_settings_load.
///
/// @param name  The feature's name.
/// @return The section. It stays valid for the life of the process.
[[nodiscard]] WSModIniSection wsmod_settings_section(const char* name);

/// Call to name the file a feature's key comes from, for a log line: the one whose section sets it, or else the file
/// the feature's section belongs in.
///
/// @param name  The feature's name.
/// @param key   The key.
/// @return "settings.ini" or "diagnostics.ini".
[[nodiscard]] const char* wsmod_settings_file(const char* name, const char* key);

#endif
