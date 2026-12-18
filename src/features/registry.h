// registry - the list of every feature in src/features/
//
// The one place that names them all. The core never does: startup.c takes this list and runs the features
// in order. Features that change how the game renders live in src/graphics/ and have their own registry there.
// Adding a feature means a new folder here and a line in registry.c's FEATURES and in one of its settings groups.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FEATURES_REGISTRY_H
#define WSMOD_FEATURES_REGISTRY_H

#include "../core/feature.h"
#include "../core/settings.h"

#include <stddef.h>

/// Call to get the features to run at startup, in the order they run. Run them before the graphics features.
///
/// @param count  Receives how many features the list has.
/// @return The list; it has static lifetime.
[[nodiscard]] const WSModFeature* const* wsmod_features_list(size_t* count);

/// Call to get the settings group for playing on a community server (custom_server, url_mapper, args_fixer): the
/// first group in a new settings.ini.
///
/// @return The group; it has static lifetime.
[[nodiscard]] const WSModSettingsGroup* wsmod_features_server_group();

/// Call to get the settings group of performance features (job_workers): after the graphics group.
///
/// @return The group; it has static lifetime.
[[nodiscard]] const WSModSettingsGroup* wsmod_features_performance_group();

/// Call to get the settings group of fixes that only some players need.
///
/// @return The group; it has static lifetime.
[[nodiscard]] const WSModSettingsGroup* wsmod_features_fixes_group();

/// Call to get the settings group of diagnostics: the last group in a new settings.ini.
///
/// @return The group; it has static lifetime.
[[nodiscard]] const WSModSettingsGroup* wsmod_features_diagnostics_group();

#endif
