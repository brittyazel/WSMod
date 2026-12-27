// options - the terrain_fine_detail feature's settings: the [terrain_fine_detail] section of wsmod/settings.ini,
// which has no keys, and of wsmod/diagnostics.ini (its debug_* key). Pure C (host-testable).
//
// The text new files get for the section, and reading it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TERRAIN_FINE_DETAIL_OPTIONS_H
#define WSMOD_TERRAIN_FINE_DETAIL_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>

/// The keys of the [terrain_fine_detail] section, ending with a nullptr.
extern const char* const WSMOD_TERRAIN_FINE_DETAIL_KEYS[];

/// The settings read from the [terrain_fine_detail] section.
typedef struct {
    bool debug_show_detail; ///< Tint the ground green where it is drawn with detail, red by how much is added, and blue
                            ///< by how much of the second detail.
} WSModTerrainFineDetailOptions;

/// The comment written above the [terrain_fine_detail] line in a new settings.ini.
#define WSMOD_TERRAIN_FINE_DETAIL_DESCRIPTION \
    "# On by default. Sharper ground up close: the game stretches each ground texture over 1 to 128 m, so near\n" \
    "# the camera one of its texels covers many pixels and the ground looks blurred next to everything else. This\n" \
    "# adds the fine grain of the same texture, read again at a finer scale, where the ground is close enough to\n" \
    "# be blurred, and leaves distant ground, the textures' colours and where each one shows as they were.\n" \
    "# While the game runs, creating the file wsmod\\terrain_fine_detail_off in the game folder turns it off, to\n" \
    "# compare (deleting it turns it on again).\n"

/// The text of the [terrain_fine_detail] section for a new settings.ini, without the [terrain_fine_detail] line. It
/// reads back as the defaults; a test checks that.
#define WSMOD_TERRAIN_FINE_DETAIL_DEFAULT_SETTINGS ""

/// The section of diagnostics.ini: the debugging keys.
#define WSMOD_TERRAIN_FINE_DETAIL_DIAGNOSTICS_SETTINGS \
    "# yes = tint the ground green where it is drawn with the grain's shader, red by how much grain it\n" \
    "# gets, and blue by how much of the second, finer grain that very stretched ground gets\n" \
    "debug_show_detail = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [terrain_fine_detail] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_terrain_fine_detail_options_read(const WSModIniSection* section,
                                                          WSModTerrainFineDetailOptions* out, char* err,
                                                          size_t err_size);

#endif
