// options - the autoloot feature's settings: the [autoloot] section of wsmod/settings.ini. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_AUTOLOOT_OPTIONS_H
#define WSMOD_AUTOLOOT_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>

/// `in_groups` when it is not set.
#define WSMOD_AUTOLOOT_DEFAULT_IN_GROUPS no

/// The keys of the [autoloot] section, ending with a nullptr.
extern const char* const WSMOD_AUTOLOOT_KEYS[];

/// The settings read from the [autoloot] section.
typedef struct {
    bool in_groups; ///< Whether it also loots in a group or a raid.
} WSModAutolootOptions;

/// The comment written above the [autoloot] line in a new settings.ini.
#define WSMOD_AUTOLOOT_DESCRIPTION \
    "# Off by default. Takes the loot around you by itself, half a second after it drops, as the game's own key for\n" \
    "# it does (V, if not changed). It waits while your bags lack room for all of it, as the server would send the\n" \
    "# rest by mail.\n"

/// The text of the [autoloot] section for a new settings.ini, without the [autoloot] line. It reads back as the
/// defaults; a test checks that.
#define WSMOD_AUTOLOOT_DEFAULT_SETTINGS \
    "# yes: also in a group or a raid, where loot that is free for all goes to whoever takes it first\n" \
    "in_groups = " WSMOD_INI_TEXT(WSMOD_AUTOLOOT_DEFAULT_IN_GROUPS) "\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [autoloot] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_autoloot_options_read(const WSModIniSection* section, WSModAutolootOptions* out, char* err,
                                               size_t err_size);

#endif
