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

/// `map_size` when it is not set, in texels across (0 would be the game's size).
#define WSMOD_SHADOWS_DEFAULT_MAP_SIZE 8192
/// The largest `map_size` accepted (0, 4096, 8192 or 16384 are used; others mean 0).
#define WSMOD_SHADOWS_MAX_MAP_SIZE 16384
/// `shadow_darkness_percent` when it is not set: how much of the sky's light a shadow takes away too.
#define WSMOD_SHADOWS_DEFAULT_DARKNESS_PERCENT 30
/// The largest `shadow_darkness_percent` accepted (the smallest is 0).
#define WSMOD_SHADOWS_MAX_DARKNESS_PERCENT 100

/// The keys of the [shadows] section, ending with a nullptr.
extern const char* const WSMOD_SHADOWS_KEYS[];

/// The settings read from the [shadows] section.
typedef struct {
    uint32_t map_size; ///< The shadow map's size: 0 (the game's), 4096, 8192 or 16384.
    uint32_t map_size_ignored; ///< A map_size that is in range but none of those, so 0 was used; 0 if none.
    uint32_t shadow_darkness_percent; ///< How much of the sky's light a shadow takes away, in percent.
    bool debug_log_shadow; ///< Log the shadow constants.
    bool debug_log_cost; ///< Log the GPU and CPU time.
    bool debug_log_recorded; ///< Log how the map's draws recorded on other threads (parallel_draws) get ours.
} WSModShadowsOptions;

/// The comment written above the [shadows] line in a new settings.ini.
#define WSMOD_SHADOWS_DESCRIPTION \
    "# On by default. Sharper sun shadows: the game spreads its one shadow map over far more ground than its\n" \
    "# shadows reach, so they come out soft. This fits the map to where shadows are drawn and smooths their\n" \
    "# edges, lets shadows darken the sky's light too (characters' and other low things', not tree canopies'),\n" \
    "# and leaves out the soft dark disc the game draws under each character. Cannot be on together with\n" \
    "# frame_probe.\n"

/// The text of the [shadows] section for a new settings.ini, without the [shadows] line. It reads back as the
/// defaults; a test checks that.
#define WSMOD_SHADOWS_DEFAULT_SETTINGS \
    "# the shadow map's size, in texels across: the game's is at most 4096. Larger is sharper at every distance\n" \
    "# (8192: about twice as sharp as 4096 at the game's full reach), and takes more video memory (8192: 128 MB,\n" \
    "# 16384: 512 MB). 0 = the game's size. 0, 4096, 8192 or 16384\n" \
    "map_size = " WSMOD_INI_TEXT(WSMOD_SHADOWS_DEFAULT_MAP_SIZE) "\n" \
    "# how dark shadows are, in percent of the sky's light they take away as well as the sun's: 0 leaves them\n" \
    "# faint where the sun is weak. Your character's and those within 6 m of it also under a tree's canopy.\n" \
    "# Fully only with ssao on (it draws the shaders that apply it). 0-" \
    WSMOD_INI_TEXT(WSMOD_SHADOWS_MAX_DARKNESS_PERCENT) "\n" \
    "shadow_darkness_percent = " WSMOD_INI_TEXT(WSMOD_SHADOWS_DEFAULT_DARKNESS_PERCENT) "\n"

/// The section of diagnostics.ini: the debugging keys, which fill the log.
#define WSMOD_SHADOWS_DIAGNOSTICS_SETTINGS \
    "# yes = log the shadow constants (the area the map spans, its filter, how far shadows reach) every 10 seconds,\n" \
    "# and the constants and depth bias of the draws that render the shadow map every minute, and every 5 seconds\n" \
    "# where the player and the other bodies are, and how many characters' draws are near enough for the\n" \
    "# character map\n" \
    "# (with it on, creating an empty file wsmod\\dump_shadow_draws in the game folder logs every draw of the\n" \
    "# next shadow pass, then deletes the file)\n" \
    "debug_log_shadow = no\n" \
    "# yes = log the GPU time of the game's shadow pass, of our filter and copy, and of the whole frame, and the\n" \
    "# CPU time the features' hooks take, every 10 seconds. The character map (the characters near the player\n" \
    "# drawn again so their shadows darken the sky's light under trees too) is left out every other 10 seconds,\n" \
    "# to compare\n" \
    "debug_log_cost = no\n" \
    "# with parallel_draws on: yes = log every 10 seconds how the shadow map's draws recorded on other threads were\n" \
    "# given our viewport and depth bias, and one such draw and one on the main thread in detail\n" \
    "debug_log_recorded = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults. A map_size in range that
/// is not one of the sizes offered is not an error: map_size becomes 0 and map_size_ignored says what was asked.
///
/// @param section   The [shadows] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_shadows_options_read(const WSModIniSection* section, WSModShadowsOptions* out, char* err,
                                              size_t err_size);

#endif
