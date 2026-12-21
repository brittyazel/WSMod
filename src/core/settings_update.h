// settings_update - what an update of WSMod's settings files keeps
//
// Each settings file starts with the version of WSMod that made it ("# WSMod 0.2.0 settings"). When another version
// starts, settings.c keeps the file as a backup and makes a new one, carrying over the values the player chose; the
// two rules for that are here, without touching Windows, so they are host-tested.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SETTINGS_UPDATE_H
#define WSMOD_SETTINGS_UPDATE_H

#include "feature.h"

#include <stddef.h>

/// Call to read which version of WSMod made a settings file, from its first line: "# WSMod <version> ...".
///
/// @param text      The file's text.
/// @param out       Receives the version.
/// @param out_size  Size of `out`, in bytes.
/// @return False if the first line names no version (a file made before versions were written, or edited), or it
///         does not fit; `out` is then empty.
[[nodiscard]] bool wsmod_settings_update_version(const char* text, char* out, size_t out_size);

/// Call for each value an older settings file sets, to decide whether the new file keeps it. A value is the player's
/// unless the feature changed that key's default since `version` and the value is still the old default
/// (WSModDefaultChange), which then gives way to the new one. Compared without regard to case.
///
/// @param feature  The feature whose section it is.
/// @param key      The key.
/// @param value    The value the older file sets.
/// @param version  The version that made the older file; "" if it did not say.
/// @return True if the new file keeps the value.
[[nodiscard]] bool wsmod_settings_update_keeps(const WSModFeature* feature, const char* key, const char* value,
                                               const char* version);

#endif
