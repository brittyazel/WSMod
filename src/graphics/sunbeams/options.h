// options - the sunbeams feature's settings: the [sunbeams] section of wsmod/settings.ini. Pure C (host-testable).
//
// The debugging keys, the text the settings files get for the section, reading it, and how beams look: values fixed
// here, which debug_tune's file can change while the game runs.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SUNBEAMS_OPTIONS_H
#define WSMOD_SUNBEAMS_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// The keys of the [sunbeams] section, ending with a nullptr.
extern const char* const WSMOD_SUNBEAMS_KEYS[];

/// How beams look, in whole numbers, as debug_tune's file has them.
typedef struct {
    uint32_t strength_percent; ///< How bright they are.
    uint32_t reach_m; ///< How far from the camera the air is looked at, in metres.
    uint32_t haze_percent; ///< How bright the air is between the beams, where there is shade around.
    uint32_t none_below_m; ///< Up to this height above the player's feet there are no beams, in metres.
    uint32_t full_above_m; ///< And from this one on they are there in full.
    bool show_only; ///< The beams alone, on black.
} WSModSunbeamsLook;

/// The settings.
typedef struct {
    WSModSunbeamsLook look;
    bool debug_tune; ///< Read the look from wsmod\sunbeams_tune.txt while the game runs.
    bool debug_log_cost; ///< Log the GPU time.
} WSModSunbeamsOptions;

/// The comment written above the [sunbeams] line in a new settings.ini.
#define WSMOD_SUNBEAMS_DESCRIPTION \
    "# Off by default: an experiment. Beams of sunlight in the air where the sun comes through trees or past\n" \
    "# buildings, brightest when you look towards it. They need the game's own shadows turned on\n"

/// The text of the [sunbeams] section for a new settings.ini, without the [sunbeams] line.
#define WSMOD_SUNBEAMS_DEFAULT_SETTINGS ""

/// The section of diagnostics.ini: the debugging keys.
#define WSMOD_SUNBEAMS_DIAGNOSTICS_SETTINGS \
    "# yes = read how beams look from wsmod\\sunbeams_tune.txt while the game runs: strength_percent, reach_m,\n" \
    "# haze_percent, none_below_m, full_above_m, show_only\n" \
    "debug_tune = no\n" \
    "# yes = log the GPU time of the beams every 10 seconds\n" \
    "debug_log_cost = no\n"

/// Call with the feature's section to get its settings.
///
/// @param section   The [sunbeams] section.
/// @param out       Receives the settings, the look as it is fixed here.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_sunbeams_options_read(const WSModIniSection* section, WSModSunbeamsOptions* out, char* err,
                                               size_t err_size);

/// Call with the text of debug_tune's file, `key = value` lines, to get the look it asks for.
///
/// @param text      The text; empty for the fixed look.
/// @param look      Receives the look, with the fixed values for keys it does not set; left as it was on failure.
/// @param err       Receives a one-line message if the text is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong or a key is not known.
[[nodiscard]] bool wsmod_sunbeams_look_read(const char* text, WSModSunbeamsLook* look, char* err, size_t err_size);

#endif
