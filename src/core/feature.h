// feature - the contract between the core and a feature
//
// A feature is one self-contained change to the game's behavior: a setting it applies, a bug it works around,
// something it adds. The core owns WSMod's rules (settings, the command line, mods) and the platform the means
// (hooks, memory, the game's device); a feature owns only its own policy and is built on top of them. The core never
// names a feature: the lists live in features/registry.c, fixes/registry.c, gameplay/registry.c,
// performance/registry.c, and graphics/registry.c, and startup.c runs each in order, just before the mods.
//
// Each feature has a [section] named after it in wsmod/settings.ini, or, for a diagnostic (the DIAGNOSTICS group),
// in wsmod/diagnostics.ini. Every feature accepts `enabled = yes|no` there; the core handles that, so a feature never
// has to. Whether it is on when the file does not say is the feature's `enabled_by_default`. A feature's own keys are
// its business. Keys a player has no use for (`debug_*`: logging, showing a pass) go into a section of the feature's
// in diagnostics.ini instead of settings.ini; the feature reads one section, looked up in diagnostics.ini first.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FEATURE_H
#define WSMOD_FEATURE_H

#include "../utils/ini.h"

/// A default a feature changed in a release. A settings file made by an older version (or by one too old to say)
/// wrote `value` for `key` as the default, so when such a file is updated, a value still equal to `value` is taken as
/// that old default, not as the player's choice, and the new file gets the new default instead.
typedef struct {
    const char* version; ///< The first version whose files have the new default; nullptr ends a list.
    const char* key; ///< The key, in the feature's section (`enabled` too).
    const char* value; ///< The default it had before.
} WSModDefaultChange;

/// One feature. Define it in the feature's own folder and list it in its folder's registry.c (src/features/,
/// src/fixes/, src/gameplay/, src/performance/, or src/graphics/).
typedef struct WSModFeature {
    /// Short name, also the name of its [section] in settings.ini. Letters, digits, and underscores only.
    const char* name;

    /// Whether the feature runs when settings.ini does not say (no section, or no `enabled` key). A change to
    /// the game's behavior that most users want is on by default; a workaround or a diagnostic that only some
    /// need is off by default.
    bool enabled_by_default;

    /// A comment explaining the feature, written into settings.ini above the feature's [section] line when the file is
    /// first created: lines that each start with "# " and end with a newline. nullptr for none.
    const char* description;

    /// The text of the feature's section, without the [name] line, written into settings.ini when the file is
    /// first created. The core writes the section's first line itself, `enabled = yes` or `enabled = no` to match
    /// `enabled_by_default`, so do not include it. Show every key with its default value, none commented out. nullptr
    /// if it has no settings.
    const char* default_settings;

    /// The text of the feature's section in diagnostics.ini, for a feature that is not a diagnostic itself: its
    /// `debug_*` keys with their defaults, as default_settings shows the others. nullptr if it has none.
    const char* diagnostics_settings;
    /// The keys the feature understands, ending with a nullptr, or nullptr if it has none. `enabled` is always known.
    /// The core warns about any other key in the feature's section, to catch typos.
    const char* const* keys;

    /// The defaults the feature has changed (see WSModDefaultChange), ending with an entry whose version is nullptr;
    /// nullptr if none. Add one whenever a release changes a default, so an updated settings file takes the new one.
    const WSModDefaultChange* changed_defaults;

    /// The name the feature had in an earlier release, so that an updated settings file keeps what its section set;
    /// nullptr if it had no other.
    const char* former_name;

    /// Called once, on the game's main thread, just before the game's own entry point runs, with the feature's
    /// section of settings.ini. It must never fail the caller: log the problem, leave the game as it was, and
    /// return. Check wsmod_ini_section_usable if running with default settings would be unsafe when the file
    /// has a mistake.
    void (*apply)(const WSModIniSection* settings);
} WSModFeature;

#endif
