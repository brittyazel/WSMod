// registry - the list of every feature in src/fixes/, the ones that mend mistakes of the game itself
//
// What belongs here: the original client does something wrong on any server, for any player, and the feature makes it
// do what it was meant to. What makes today's servers work is in src/features/.
// The one place that names them all. startup.c runs this list after src/features/'s. Adding one means a new folder here
// and a line in registry.c.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FIXES_REGISTRY_H
#define WSMOD_FIXES_REGISTRY_H

#include "../core/feature.h"
#include "../core/settings.h"

#include <stddef.h>

/// Call to get the fixes to run at startup, in the order they run.
///
/// @param count  Receives how many features the list has.
/// @return The list; it has static lifetime.
[[nodiscard]] const WSModFeature* const* wsmod_fixes_list(size_t* count);

/// Call to get the same features as one settings group, written into a new settings.ini under the FIXES banner.
///
/// @return The group; it has static lifetime.
[[nodiscard]] const WSModSettingsGroup* wsmod_fixes_settings_group();

#endif
