// options - the lighting feature's settings: the [lighting] section of wsmod/settings.ini. Pure C (host-testable).
//
// How the light looks is fixed here (WSMOD_LIGHTING_DEFAULT_*): the values belong together, and with shadows' and
// ssao's. The section has only the debugging keys, one of which, debug_tune, reads other values from a file while the
// game runs, to work on them. Also here: what the shaders and the lights are given for them.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_OPTIONS_H
#define WSMOD_LIGHTING_OPTIONS_H

#include "light_balance.h"

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// The keys of the [lighting] section, ending with a nullptr.
extern const char* const WSMOD_LIGHTING_KEYS[];

/// How the light looks, and the settings read from the [lighting] section.
typedef struct {
    uint32_t sun_from_sky_percent; ///< How much of the sky's sunward light the sun gets instead.
    uint32_t moon_saturation_percent; ///< How much of its colour the moonlight keeps.
    uint32_t sky_percent; ///< How much of the rest of the sky's light stays.
    uint32_t sky_night_percent; ///< And of that at night: with less the moon's light has dark shadows.
    uint32_t sky_brightness_percent; ///< How bright a bright sky is behind its clouds; 100: as in the game.
    uint32_t sky_haze_percent; ///< How much of the sky the haze over it hides at least.
    uint32_t keep_hue_percent; ///< How much of its hue a colour brighter than that keeps.
    uint32_t sun_shine_percent; ///< How bright the suns in the sky are; 100: as in the game.
    uint32_t room_to_shade_percent; ///< How far a room brighter than the shade outdoors comes down to that.
    uint32_t room_glow_start_percent; ///< The least light that glows in rooms, of that outdoors; 0: as in the game.
    uint32_t ground_most_percent; ///< How bright lamps outdoors may make the ground, of white, with the light it has.
    uint32_t lamp_most_percent; ///< How strong they are at most; 100: as in the game.
    uint32_t lamp_least_percent; ///< And at least, on bright ground.
    uint32_t lamp_reach_percent; ///< How far they reach; 100: as in the game.
    uint32_t highlight_start_percent; ///< Colours brighter than this are rolled off; 100: none, cut off at white.
    uint32_t bloom_limit_percent; ///< The brightest light the bloom is given.
    bool debug_show_clipped; ///< Paint each pixel whose light the game's 8-bit targets would have cut off.
    bool debug_log_clipped; ///< Log how much of the picture that is, every 10 seconds.
    bool debug_tune; ///< Read other values for the light from wsmod\lighting_tune.txt while the game runs.
} WSModLightingOptions;

/// The settings as the shaders take them: lighting.hlsl's constant buffer `settings`. 1 is white.
typedef struct {
    float highlight_start; ///< Colours whose brightest channel is above this are rolled off.
    float light_limit; ///< The light is cut off at this before the bloom is added.
    float bloom_limit; ///< The brightest light the bloom is given, 1 to 4.
    float sky_brightness; ///< What a sky as bright as white is multiplied by at this hour: 1 at night.
    float keep_hue; ///< How much of its hue a colour above highlight_start keeps, 0 to 1.
    float unused[3];
} WSModLightingConstants;

#define WSMOD_LIGHTING_MAX_SUN_FROM_SKY_PERCENT 100
#define WSMOD_LIGHTING_DEFAULT_SUN_FROM_SKY_PERCENT 50
#define WSMOD_LIGHTING_MAX_MOON_SATURATION_PERCENT 100
#define WSMOD_LIGHTING_DEFAULT_MOON_SATURATION_PERCENT 10
#define WSMOD_LIGHTING_MIN_SKY_PERCENT 25
#define WSMOD_LIGHTING_MAX_SKY_PERCENT 100
#define WSMOD_LIGHTING_DEFAULT_SKY_PERCENT 100
#define WSMOD_LIGHTING_MIN_SKY_BRIGHTNESS_PERCENT 50
#define WSMOD_LIGHTING_MAX_SKY_BRIGHTNESS_PERCENT 100
#define WSMOD_LIGHTING_DEFAULT_SKY_BRIGHTNESS_PERCENT 85
#define WSMOD_LIGHTING_MAX_SKY_HAZE_PERCENT 100
#define WSMOD_LIGHTING_DEFAULT_SKY_HAZE_PERCENT 30
#define WSMOD_LIGHTING_DEFAULT_SKY_NIGHT_PERCENT 14
#define WSMOD_LIGHTING_MAX_SKY_NIGHT_PERCENT 100
#define WSMOD_LIGHTING_MAX_KEEP_HUE_PERCENT 100
#define WSMOD_LIGHTING_DEFAULT_KEEP_HUE_PERCENT 20
#define WSMOD_LIGHTING_MAX_SUN_SHINE_PERCENT 2000
#define WSMOD_LIGHTING_DEFAULT_SUN_SHINE_PERCENT 400
#define WSMOD_LIGHTING_MAX_ROOM_TO_SHADE_PERCENT 100
#define WSMOD_LIGHTING_DEFAULT_ROOM_TO_SHADE_PERCENT 50
#define WSMOD_LIGHTING_MAX_GROUND_MOST_PERCENT 400
#define WSMOD_LIGHTING_DEFAULT_GROUND_MOST_PERCENT 100
#define WSMOD_LIGHTING_MAX_ROOM_GLOW_START_PERCENT 400
#define WSMOD_LIGHTING_DEFAULT_ROOM_GLOW_START_PERCENT 100
#define WSMOD_LIGHTING_MAX_LAMP_PERCENT 400
#define WSMOD_LIGHTING_DEFAULT_LAMP_MOST_PERCENT 125
#define WSMOD_LIGHTING_DEFAULT_LAMP_LEAST_PERCENT 25
#define WSMOD_LIGHTING_MIN_LAMP_REACH_PERCENT 100
#define WSMOD_LIGHTING_MAX_LAMP_REACH_PERCENT 200
#define WSMOD_LIGHTING_DEFAULT_LAMP_REACH_PERCENT 115
#define WSMOD_LIGHTING_MIN_HIGHLIGHT_START_PERCENT 50
#define WSMOD_LIGHTING_MAX_HIGHLIGHT_START_PERCENT 100
#define WSMOD_LIGHTING_DEFAULT_HIGHLIGHT_START_PERCENT 95
#define WSMOD_LIGHTING_MIN_BLOOM_LIMIT_PERCENT 100
#define WSMOD_LIGHTING_MAX_BLOOM_LIMIT_PERCENT 400
#define WSMOD_LIGHTING_DEFAULT_BLOOM_LIMIT_PERCENT 200

/// The comment written above the [lighting] line in a new settings.ini.
#define WSMOD_LIGHTING_DESCRIPTION \
    "# Off by default: an experiment. In the game most light comes from the whole sky, even most of the sun's, so\n" \
    "# shadows are faint and nothing says where the sun is. This gives the sun its light back: what it shines on\n" \
    "# stays as bright, what it does not gets darker. Lamps are stronger in the dark and weaker on bright ground. Light\n" \
    "# brighter than white is kept and eased towards white, where the game cuts it off and bright things go flat.\n" \
    "# It uses more video memory and a little more of the graphics card's time.\n"

/// The text of the [lighting] section for a new settings.ini: only `enabled`. How the light looks is not a setting.
#define WSMOD_LIGHTING_DEFAULT_SETTINGS ""

/// The section of diagnostics.ini: the debugging keys.
#define WSMOD_LIGHTING_DIAGNOSTICS_SETTINGS \
    "# yes = paint what the game's 8-bit light would have cut off: yellow up to 1.25 times white, orange up to 2,\n" \
    "# red up to 4, magenta above, and cyan for values that are not numbers\n" \
    "debug_show_clipped = no\n" \
    "# yes = log how much of the picture that is, every 10 seconds\n" \
    "debug_log_clipped = no\n" \
    "# yes = read other values for the light from wsmod\\lighting_tune.txt while the game runs, to work on them\n" \
    "# (lines like sun_from_sky_percent = 40)\n" \
    "debug_tune = no\n"

/// Call with the feature's section to get the light's values and the debugging keys. Unset keys keep their defaults.
///
/// @param section   The [lighting] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_lighting_options_read(const WSModIniSection* section, WSModLightingOptions* out, char* err,
                                               size_t err_size);

/// Call to change the light's values by what the file debug_tune reads says.
///
/// @param text      The file: a "key = value" line for each value to change.
/// @param options   The settings; those the text has are changed, or none if it has a mistake.
/// @param err       Receives a one-line message if it has one (its line numbers are one too high).
/// @param err_size  Size of `err`, in bytes.
/// @return False if it has a mistake.
[[nodiscard]] bool wsmod_lighting_options_tune(const char* text, WSModLightingOptions* options, char* err,
                                               size_t err_size);

/// Call for how the game's lights are shared out.
///
/// @param options  The settings.
/// @return It.
[[nodiscard]] WSModLightBalance wsmod_lighting_balance(const WSModLightingOptions* options);

/// Call for what the shaders are given.
///
/// @param options   The settings.
/// @param original  Give the game's own picture instead: light, bloom and colours cut off at white, whatever is set.
/// @param day       How much of a day it is, 0 to 1: a night's sky stays as bright as it is.
/// @return The constants.
[[nodiscard]] WSModLightingConstants wsmod_lighting_constants(const WSModLightingOptions* options, bool original,
                                                              float day);

#endif
