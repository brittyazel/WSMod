// registry - the list of every feature in src/performance/, the ones that make the game run faster
//
// The one place that names them all. startup.c runs this list after src/features/'s and before src/graphics/'s.
// Adding one means a new folder here and a line in each of registry.c's two lists.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PERFORMANCE_REGISTRY_H
#define WSMOD_PERFORMANCE_REGISTRY_H

#include "../core/feature.h"
#include "../core/settings.h"

#include <stddef.h>

/// Call to get the performance features to run at startup, in the order they run. Run them after the features in
/// src/features/ and before those in src/graphics/.
///
/// @param count  Receives how many features the list has.
/// @return The list; it has static lifetime.
[[nodiscard]] const WSModFeature* const* wsmod_performance_list(size_t* count);

/// Call to get the same features as one settings group, in the order their sections are written into a new
/// settings.ini under the PERFORMANCE banner.
///
/// @return The group; it has static lifetime.
[[nodiscard]] const WSModSettingsGroup* wsmod_performance_settings_group();

#endif
