// registry - the list of every feature in src/gameplay/, the ones that make the game nicer to play and use
//
// What belongs here: the game does what it was meant to, and the feature has it do that in a better way: its windows,
// its controls. What mends a mistake of the game's is in src/fixes/, how it looks in src/graphics/.
// The one place that names them all. startup.c runs this list after src/fixes/'s. Adding one means a new folder here
// and a line in registry.c.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAMEPLAY_REGISTRY_H
#define WSMOD_GAMEPLAY_REGISTRY_H

#include "../core/feature.h"
#include "../core/settings.h"

#include <stddef.h>

/// Call to get the gameplay features to run at startup, in the order they run.
///
/// @param count  Receives how many features the list has.
/// @return The list; it has static lifetime.
[[nodiscard]] const WSModFeature* const* wsmod_gameplay_list(size_t* count);

/// Call to get the same features as one settings group, written into a new settings.ini under the GAMEPLAY banner.
///
/// @return The group; it has static lifetime.
[[nodiscard]] const WSModSettingsGroup* wsmod_gameplay_settings_group();

#endif
