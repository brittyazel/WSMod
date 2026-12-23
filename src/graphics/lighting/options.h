// options - the lighting feature's settings: the [lighting] section of wsmod/settings.ini. Pure C (host-testable).
//
// The keys, the text a new settings.ini and diagnostics.ini get for the section, reading the section, and what the
// shaders are given for it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_OPTIONS_H
#define WSMOD_LIGHTING_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// The keys of the [lighting] section, ending with a nullptr.
extern const char* const WSMOD_LIGHTING_KEYS[];

/// The settings read from the [lighting] section.
typedef struct {
    uint32_t highlight_start_percent; ///< Colours brighter than this are rolled off; 100: none, cut off at white.
    uint32_t bloom_limit_percent; ///< The brightest light the bloom is given.
    bool debug_show_clipped; ///< Paint each pixel whose light the game's 8-bit targets would have cut off.
    bool debug_log_clipped; ///< Log how much of the picture that is, every 10 seconds.
} WSModLightingOptions;

/// The settings as the shaders take them: lighting.hlsl's constant buffer `settings`. 1 is white.
typedef struct {
    float highlight_start; ///< Colours whose brightest channel is above this are rolled off.
    float light_limit; ///< The light is cut off at this before the bloom is added.
    float bloom_limit; ///< The brightest light the bloom is given, 1 to 4.
    float padding; ///< A constant buffer's size is a multiple of 16 bytes.
} WSModLightingConstants;

#define WSMOD_LIGHTING_MIN_HIGHLIGHT_START_PERCENT 50
#define WSMOD_LIGHTING_MAX_HIGHLIGHT_START_PERCENT 100
#define WSMOD_LIGHTING_DEFAULT_HIGHLIGHT_START_PERCENT 80
#define WSMOD_LIGHTING_MIN_BLOOM_LIMIT_PERCENT 100
#define WSMOD_LIGHTING_MAX_BLOOM_LIMIT_PERCENT 400
#define WSMOD_LIGHTING_DEFAULT_BLOOM_LIMIT_PERCENT 200

/// The comment written above the [lighting] line in a new settings.ini.
#define WSMOD_LIGHTING_DESCRIPTION \
    "# Off by default: an experiment. The game cuts off all light brighter than white, so a bright sky, the sun, lit\n" \
    "# screens and glints go flat. This keeps that light (16-bit float) and rolls it off smoothly below white.\n" \
    "# It uses more video memory and a little more of the graphics card's time.\n"

/// The text of the [lighting] section for a new settings.ini, without the [lighting] line. It reads back as the
/// defaults; a test checks that.
#define WSMOD_LIGHTING_DEFAULT_SETTINGS \
    "# colours brighter than this percentage of white (50 to 100) are eased towards white instead of cut off at it;\n" \
    "# lower keeps more shading in bright things but dims them more, 100 = cut off, as the game does\n" \
    "highlight_start_percent = 80\n" \
    "# how bright light may be for the glow round bright things, in percent of white (100 to 400); 100 = the game's\n" \
    "# own glow, higher = the sun, screens and glints glow more\n" \
    "bloom_limit_percent = 200\n"

/// The section of diagnostics.ini: the debugging keys.
#define WSMOD_LIGHTING_DIAGNOSTICS_SETTINGS \
    "# yes = paint what the game's 8-bit light would have cut off: yellow up to 1.25 times white, orange up to 2,\n" \
    "# red up to 4, magenta above, and cyan for values that are not numbers\n" \
    "debug_show_clipped = no\n" \
    "# yes = log how much of the picture that is, every 10 seconds\n" \
    "debug_log_clipped = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [lighting] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_lighting_options_read(const WSModIniSection* section, WSModLightingOptions* out, char* err,
                                               size_t err_size);

/// Call for what the shaders are given.
///
/// @param options   The settings.
/// @param original  Give the game's own picture instead: light, bloom and colours cut off at white, whatever is set.
/// @return The constants.
[[nodiscard]] WSModLightingConstants wsmod_lighting_constants(const WSModLightingOptions* options, bool original);

#endif
