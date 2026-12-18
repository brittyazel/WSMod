// registry - the list of every feature in src/graphics/, the ones that change how the game renders
//
// The one place that names them all. startup.c runs this list last, after src/features/'s and src/performance/'s, so
// frame_probe has hooked D3D11 before any of these looks at the device. Adding one means a new folder here and a line
// in each of registry.c's two lists.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GRAPHICS_REGISTRY_H
#define WSMOD_GRAPHICS_REGISTRY_H

#include "../core/feature.h"
#include "../core/settings.h"

#include <stddef.h>

/// Call to get the graphics features to run at startup, in the order they run. Run them last, after the features in
/// src/features/ and src/performance/.
///
/// @param count  Receives how many features the list has.
/// @return The list; it has static lifetime.
[[nodiscard]] const WSModFeature* const* wsmod_graphics_list(size_t* count);

/// Call to get the same features as one settings group, in the order their sections are written into a new
/// settings.ini under the GRAPHICS banner (which is not the order they run in).
///
/// @return The group; it has static lifetime.
[[nodiscard]] const WSModSettingsGroup* wsmod_graphics_settings_group();

#endif
