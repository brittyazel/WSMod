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

/// `shadow_distance_m` when it is not set.
#define WSMOD_SHADOWS_DEFAULT_DISTANCE_M 70
/// The smallest `shadow_distance_m` accepted: the game's own distance with its largest map (45.3 m; 32 at 2048 texels,
/// 22.6 at 1024).
#define WSMOD_SHADOWS_MIN_DISTANCE_M 45
/// The largest: the game's largest map goes this far whichever way the camera looks. (Smaller ones, and narrower
/// screens, end sooner: shadow_filter.hlsl's GAME_FADE_IN.)
#define WSMOD_SHADOWS_MAX_DISTANCE_M 90
/// How much of the sky's light a shadow takes away as well as the sun's, in percent. Not a setting: it belongs with how
/// strong lighting makes the sun and how much ssao darkens. Fully only with ssao on, which draws the shaders that apply
/// it.
#define WSMOD_SHADOWS_DARKNESS_PERCENT 10
/// The same for a character's shadow where it stands in the shade, which has no sun for it to take: at 10 it hardly
/// showed there.
#define WSMOD_SHADOWS_SHADE_DARKNESS_PERCENT 20

/// The keys of the [shadows] section, ending with a nullptr.
extern const char* const WSMOD_SHADOWS_KEYS[];

/// The settings read from the [shadows] section.
typedef struct {
    uint32_t shadow_distance_m; ///< How far from the camera shadows show, in metres.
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
    " to " WSMOD_INI_TEXT(WSMOD_SHADOWS_MAX_DISTANCE_M) "). Further costs a little more; they are as\n" \
    "# sharp at any distance. The game's own end at 45 m with its highest shadow option, sooner with others.\n" \
    "# With others these can end sooner too, whatever is set here: at about 50 m with a shadow map of 2048 texels\n" \
    "shadow_distance_m = " WSMOD_INI_TEXT(WSMOD_SHADOWS_DEFAULT_DISTANCE_M) "\n"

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
