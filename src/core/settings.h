// settings - wsmod/settings.ini, the one file of settings for every feature
//
// The file has one [section] per feature, in groups (server, graphics, ...) that each start with a banner. It is
// created on the first start from the features' default settings and never overwritten, so a user's edits are
// kept; a feature that is missing from it, for example one added by a later version, simply uses its defaults.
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

/// Call once at startup, before any feature runs: read settings.ini (creating it with the features' defaults
/// if it is missing), parse it, and warn about unknown sections and keys. Every outcome is logged and the
/// game is never failed.
///
/// @param groups  Every feature, in groups, in the order their sections go into a new file. Their defaults make
///                it up.
/// @param count   How many groups.
void wsmod_settings_load(const WSModSettingsGroup* groups, size_t count);

/// Call to get one feature's section, after wsmod_settings_load.
///
/// @param name  The feature's name.
/// @return The section. It stays valid for the life of the process.
[[nodiscard]] WSModIniSection wsmod_settings_section(const char* name);

#endif
