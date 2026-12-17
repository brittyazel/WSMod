// registry - the list of every feature the loader ships with
//
// The one place that names them all. The core never does: startup.c takes this list and runs the features
// in order. Adding a feature means a new folder here and one line in registry.c.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_REGISTRY_H
#define WSMOD_REGISTRY_H

#include "../core/feature.h"

#include <stddef.h>

/// Call to get the features to run at startup, in the order they run.
///
/// @param count  Receives how many features the list has.
/// @return The list; it has static lifetime.
[[nodiscard]] const WSModFeature* const* wsmod_registry_list(size_t* count);

/// Call to get the same features in the order their sections are written into a new settings.ini (the settings
/// players change most first), which is not the order they run in. Pass it to wsmod_settings_load.
///
/// @param count  Receives how many features the list has (as many as wsmod_registry_list's).
/// @return The list; it has static lifetime.
[[nodiscard]] const WSModFeature* const* wsmod_registry_settings_list(size_t* count);

#endif
