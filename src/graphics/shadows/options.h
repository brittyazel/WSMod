// options - the shadows feature's settings: the [shadows] section of wsmod/settings.ini. Pure C
// (host-testable).
//
// The keys, their defaults and ranges, the text a new settings.ini gets for the section, and reading the section.
// The defaults and ranges are macros so the text is built from them and cannot say something else.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOWS_OPTIONS_H
#define WSMOD_SHADOWS_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// `shadow_distance_m` when it is not set: about as far as the game's map goes, whichever way the camera looks.
#define WSMOD_SHADOWS_DEFAULT_DISTANCE_M 70
/// The smallest `shadow_distance_m` accepted: the game's own distance.
#define WSMOD_SHADOWS_MIN_DISTANCE_M 45
/// The largest: the game's map never goes further.
#define WSMOD_SHADOWS_MAX_DISTANCE_M 80
/// `shadow_darkness_percent` when it is not set: how much of the sky's light a shadow takes away too.
#define WSMOD_SHADOWS_DEFAULT_DARKNESS_PERCENT 30
/// The largest `shadow_darkness_percent` accepted (the smallest is 0).
#define WSMOD_SHADOWS_MAX_DARKNESS_PERCENT 100

/// The keys of the [shadows] section, ending with a nullptr.
extern const char* const WSMOD_SHADOWS_KEYS[];

/// The settings read from the [shadows] section.
typedef struct {
    uint32_t shadow_distance_m; ///< How far from the camera shadows show, in metres, where the map goes that far.
    uint32_t shadow_darkness_percent; ///< How much of the sky's light a shadow takes away, in percent.
    bool debug_log_cost; ///< Log the GPU and CPU time.
} WSModShadowsOptions;

/// The comment written above the [shadows] line in a new settings.ini.
#define WSMOD_SHADOWS_DESCRIPTION \
    "# On by default. Sharper sun shadows: what is near you has shadow maps of its own, finer than the game's,\n" \
    "# and every shadow's edge is smoothed. Shadows show further than the game's, darken the sky's light too\n" \
    "# (characters' and other low things', not tree canopies'), and the soft dark disc the game draws under each\n" \
    "# character is left out.\n"

/// The text of the [shadows] section for a new settings.ini, without the [shadows] line. It reads back as the
/// defaults; a test checks that.
#define WSMOD_SHADOWS_DEFAULT_SETTINGS \
    "# how far from the camera shadows show, in metres (" WSMOD_INI_TEXT(WSMOD_SHADOWS_MIN_DISTANCE_M) \
    ", the game's own, to " WSMOD_INI_TEXT(WSMOD_SHADOWS_MAX_DISTANCE_M) "). Further costs a little\n" \
    "# more; they are as sharp at any distance. The game's shadow map ends 50 to 75 m away, by which way the\n" \
    "# camera looks, and they with it\n" \
    "shadow_distance_m = " WSMOD_INI_TEXT(WSMOD_SHADOWS_DEFAULT_DISTANCE_M) "\n" \
    "# how dark shadows are, in percent of the sky's light they take away as well as the sun's: 0 leaves them\n" \
    "# faint where the sun is weak. Those of characters and low things near you also under a tree's canopy.\n" \
    "# Fully only with ssao on (it draws the shaders that apply it). 0-" \
    WSMOD_INI_TEXT(WSMOD_SHADOWS_MAX_DARKNESS_PERCENT) "\n" \
    "shadow_darkness_percent = " WSMOD_INI_TEXT(WSMOD_SHADOWS_DEFAULT_DARKNESS_PERCENT) "\n"

/// The section of diagnostics.ini: the debugging keys, which fill the log.
#define WSMOD_SHADOWS_DIAGNOSTICS_SETTINGS \
    "# yes = log the GPU time of the game's shadow pass, of our filter and copy, and of the whole frame, and the\n" \
    "# CPU time the features' hooks take, every 10 seconds\n" \
    "debug_log_cost = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [shadows] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_shadows_options_read(const WSModIniSection* section, WSModShadowsOptions* out, char* err,
                                              size_t err_size);

#endif
