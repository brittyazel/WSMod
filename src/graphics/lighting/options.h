// options - the lighting feature's settings: the [lighting] section of wsmod/settings.ini. Pure C (host-testable).
//
// The keys, the text a new settings.ini and diagnostics.ini get for the section, reading the section (and the file
// debug_tune reads), and what the shaders and the lights are given for it.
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

/// The settings read from the [lighting] section.
typedef struct {
    uint32_t sun_from_sky_percent; ///< How much of the sky's sunward light the sun gets instead.
    uint32_t moon_saturation_percent; ///< How much of its colour the moonlight keeps.
    uint32_t sky_percent; ///< How much of the rest of the sky's light stays.
    uint32_t shade_percent; ///< How strong the sky's light is by day where the sun does not reach.
    uint32_t sky_brightness_percent; ///< How bright a bright sky is behind its clouds; 100: as in the game.
    uint32_t sky_haze_percent; ///< How much of the sky the haze over it hides at least.
    bool fog_overhead; ///< Haze over what is high up too, as in the game; otherwise only by distance along the ground.
    uint32_t lamp_night_percent; ///< How strong lamps are at night; 100: as in the game.
    uint32_t lamp_day_percent; ///< And by day.
    uint32_t lamp_reach_percent; ///< How far they reach; 100: as in the game.
    uint32_t highlight_start_percent; ///< Colours brighter than this are rolled off; 100: none, cut off at white.
    uint32_t bloom_limit_percent; ///< The brightest light the bloom is given.
    bool debug_show_clipped; ///< Paint each pixel whose light the game's 8-bit targets would have cut off.
    bool debug_log_clipped; ///< Log how much of the picture that is, every 10 seconds.
    bool debug_tune; ///< Read the settings above from wsmod\lighting_tune.txt while the game runs.
} WSModLightingOptions;

/// The settings as the shaders take them: lighting.hlsl's constant buffer `settings`. 1 is white.
typedef struct {
    float highlight_start; ///< Colours whose brightest channel is above this are rolled off.
    float light_limit; ///< The light is cut off at this before the bloom is added.
    float bloom_limit; ///< The brightest light the bloom is given, 1 to 4.
    float sky_brightness; ///< What a sky as bright as white is multiplied by.
} WSModLightingConstants;

#define WSMOD_LIGHTING_MAX_SUN_FROM_SKY_PERCENT 100
#define WSMOD_LIGHTING_DEFAULT_SUN_FROM_SKY_PERCENT 10
#define WSMOD_LIGHTING_MAX_MOON_SATURATION_PERCENT 100
#define WSMOD_LIGHTING_DEFAULT_MOON_SATURATION_PERCENT 10
#define WSMOD_LIGHTING_MIN_SKY_PERCENT 25
#define WSMOD_LIGHTING_MAX_SKY_PERCENT 100
#define WSMOD_LIGHTING_DEFAULT_SKY_PERCENT 100
#define WSMOD_LIGHTING_MIN_SHADE_PERCENT 100
#define WSMOD_LIGHTING_MAX_SHADE_PERCENT 200
#define WSMOD_LIGHTING_DEFAULT_SHADE_PERCENT 130
#define WSMOD_LIGHTING_MIN_SKY_BRIGHTNESS_PERCENT 50
#define WSMOD_LIGHTING_MAX_SKY_BRIGHTNESS_PERCENT 100
#define WSMOD_LIGHTING_DEFAULT_SKY_BRIGHTNESS_PERCENT 85
#define WSMOD_LIGHTING_MAX_SKY_HAZE_PERCENT 100
#define WSMOD_LIGHTING_DEFAULT_SKY_HAZE_PERCENT 30
#define WSMOD_LIGHTING_MAX_LAMP_PERCENT 400
#define WSMOD_LIGHTING_DEFAULT_LAMP_NIGHT_PERCENT 125
#define WSMOD_LIGHTING_DEFAULT_LAMP_DAY_PERCENT 50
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
    "# stays as bright, what it does not gets darker. Lamps are stronger at night and weaker by day. Light\n" \
    "# brighter than white is kept and eased towards white, where the game cuts it off and bright things go flat.\n" \
    "# It uses more video memory and a little more of the graphics card's time.\n"

/// The text of the [lighting] section for a new settings.ini, without the [lighting] line. It reads back as the
/// defaults; a test checks that.
#define WSMOD_LIGHTING_DEFAULT_SETTINGS \
    "# how much of the sunlight in the sky's light goes to the sun instead, in percent (0 to 100); higher = a\n" \
    "# stronger sun and darker shadows, 0 = the game's\n" \
    "sun_from_sky_percent = 10\n" \
    "# how much of its colour the moonlight keeps, in percent (0 to 100); in the game it is so blue that leaves\n" \
    "# lose their own colour and shading in it, 100 = the game's\n" \
    "moon_saturation_percent = 10\n" \
    "# how much of the rest of the sky's light stays, in percent (25 to 100); the sun makes up for it, so lower =\n" \
    "# darker shadows, 100 = the game's\n" \
    "sky_percent = 100\n" \
    "# how strong the sky's light is by day where the sun does not reach, as under trees, in percent (100 to 200);\n" \
    "# sunlit places stay as they are. Only with shadows and ssao on; 100 = as everywhere\n" \
    "shade_percent = 130\n" \
    "# how bright a bright sky is behind its clouds, in percent of the game's (50 to 100); lower = clouds stand out\n" \
    "# more. A dark sky stays as it is\n" \
    "sky_brightness_percent = 85\n" \
    "# how much of the clouds (or whatever is painted on the sky) a soft haze hides by day at least, in\n" \
    "# percent (0 to 100): the more, the softer, which also hides how coarse the picture is\n" \
    "sky_haze_percent = 30\n" \
    "# yes = haze over what is high overhead too, as in the game; no = only by how far away it is along the ground,\n" \
    "# so that the tops of tall trees stay clear\n" \
    "fog_overhead = no\n" \
    "# how strong lamps outdoors are in the darkest night and under the brightest sun, in percent of the game's\n" \
    "# (0 to 400); they change with the light there. Lamps inside (houses, caves) are the game's\n" \
    "lamp_night_percent = 125\n" \
    "lamp_day_percent = 50\n" \
    "# how far they reach, in percent of the game's (100 to 200)\n" \
    "lamp_reach_percent = 115\n" \
    "# colours brighter than this percentage of white (50 to 100) are eased towards white instead of cut off at it;\n" \
    "# lower keeps more shading in bright things but dims them more, 100 = cut off, as the game does\n" \
    "highlight_start_percent = 95\n" \
    "# how bright light may be for the glow round bright things, in percent of white (100 to 400); 100 = the game's\n" \
    "# own glow, higher = the sun, screens and glints glow more\n" \
    "bloom_limit_percent = 200\n"

/// The section of diagnostics.ini: the debugging keys.
#define WSMOD_LIGHTING_DIAGNOSTICS_SETTINGS \
    "# yes = paint what the game's 8-bit light would have cut off: yellow up to 1.25 times white, orange up to 2,\n" \
    "# red up to 4, magenta above, and cyan for values that are not numbers\n" \
    "debug_show_clipped = no\n" \
    "# yes = log how much of the picture that is, every 10 seconds\n" \
    "debug_log_clipped = no\n" \
    "# yes = read the settings from wsmod\\lighting_tune.txt while the game runs, a few times a second (lines as in\n" \
    "# settings.ini's [lighting] section, only those to try)\n" \
    "debug_tune = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [lighting] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_lighting_options_read(const WSModIniSection* section, WSModLightingOptions* out, char* err,
                                               size_t err_size);

/// Call to change settings by what the file debug_tune reads says.
///
/// @param text      The file: lines as in the [lighting] section of settings.ini, without its header.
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
/// @return The constants.
[[nodiscard]] WSModLightingConstants wsmod_lighting_constants(const WSModLightingOptions* options, bool original);

#endif
