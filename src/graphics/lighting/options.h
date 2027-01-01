// options - the lighting feature's settings: the [lighting] section of wsmod/settings.ini. Pure C (host-testable).
//
// How the light looks is fixed here (the table in options.c): the values belong together, and with shadows' and ssao's.
// The section has HDR's keys, and a debugging key, debug_tune, which reads other values from a file while the game runs,
// to work on them. Also here: what the shaders and the lights are given for them.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_OPTIONS_H
#define WSMOD_LIGHTING_OPTIONS_H

#include "light_balance.h"
#include "world_skies.h"

#include "../../platform/game/far_glow.h"
#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// The peak of a usual HDR monitor, in nits: what auto takes where it is not known.
constexpr uint32_t WSMOD_HDR_USUAL_PEAK_NITS = 450;

/// The keys of the [lighting] section, ending with a nullptr.
extern const char* const WSMOD_LIGHTING_KEYS[];

/// How the light looks, and the settings read from the [lighting] section.
typedef struct {
    uint32_t sun_from_sky_percent; ///< How much of the sky's sunward light the sun gets instead.
    uint32_t night_dark_percent; ///< How far a night's sky is dimmed; 0: it is as bright as in the game.
    uint32_t sky_brightness_percent; ///< How bright a bright sky is behind its clouds; 100: as in the game.
    uint32_t sky_haze_percent; ///< How much of the sky the haze over it hides at least.
    uint32_t keep_hue_percent; ///< How much of its hue a color past white keeps.
    uint32_t sun_shine_percent; ///< How bright the suns in the sky are; 100: as in the game.
    uint32_t room_to_shade_percent; ///< How far a room brighter than the shade outdoors comes down to that.
    uint32_t room_glow_start_percent; ///< The least light that glows in rooms, of that outdoors; 0: as in the game.
    uint32_t ground_most_percent; ///< How bright lamps outdoors may make the ground, of white, with the light it has.
    uint32_t lamp_most_percent; ///< How strong they are at most; 100: as in the game.
    uint32_t lamp_least_percent; ///< And at least, on bright ground.
    uint32_t lamp_reach_percent; ///< How far they reach; 100: as in the game.
    uint32_t bloom_limit_percent; ///< The brightest light the bloom is given.
    uint32_t halo_percent; ///< How bright it is given what glows by itself; 100: as it is.
    uint32_t hdr_paper_white_nits; ///< How bright white is on an HDR monitor; 0: as the system shows other programs'.
    uint32_t hdr_peak_nits; ///< The brightest the monitor is given; 0: what it says it can.
    uint32_t hdr_expand_percent; ///< How bright the world's white is there at most, of the interface's.
    uint32_t hdr_expand_from_percent; ///< How bright a color must be to be shown brighter for that, of white.
    uint32_t hdr_glow_percent; ///< How bright what glows by itself is there at most, of without HDR.
    bool hdr; ///< Show light past white on an HDR monitor.
    bool debug_tune; ///< Read other values for the light from wsmod\lighting_tune.txt while the game runs.
} WSModLightingOptions;

/// The settings as the shaders take them: lighting.hlsl's constant buffer `settings`. 1 is white.
typedef struct {
    float light_limit; ///< The light is cut off at this before the bloom is added.
    float bloom_limit; ///< The brightest light the bloom is given, 1 to 4.
    float sky_brightness; ///< What a sky as bright as white is multiplied by at this hour: 1 at night.
    float keep_hue; ///< How much of its hue a color past white keeps, 0 to 1.
    float hdr; ///< 1: the picture goes past white; 0: it is cut off there.
    float expand; ///< How many times as bright white is shown: 1 without HDR.
    float expand_from; ///< What is darker than this stays as it is.
    float glow; ///< How many times as bright what glows by itself is shown in HDR; 1: as it is; below 0: only that.
    float halo; ///< How many times as bright the bloom is given it, with HDR and without.
    float unused[3]; ///< A constant buffer has whole rows of four.
} WSModLightingConstants;

/// The comment written above the [lighting] line in a new settings.ini.
#define WSMOD_LIGHTING_DESCRIPTION \
    "# Light that comes from somewhere. In the game most of it comes from the whole sky, even most of the sun's, so\n" \
    "# shadows are faint and nothing says where the sun is. This gives the sun its light back: what it shines on\n" \
    "# stays as bright, what it does not gets darker. Lamps are stronger in the dark and weaker on bright ground. Light\n" \
    "# brighter than white is kept, so that bright things glow and hold some of their color.\n" \
    "# It uses more video memory and a little more of the graphics card's time.\n"

/// The text of the [lighting] section for a new settings.ini. How the light looks is not a setting, but for HDR.
#define WSMOD_LIGHTING_DEFAULT_SETTINGS \
    "# yes = on an HDR monitor, show the sun, glints, and lit screens far brighter than white, white clouds and other\n" \
    "# bright things somewhat brighter, and everything in finer steps. The darker tones, strong colors, and the\n" \
    "# interface stay as bright as they are. Turn HDR on in the system first, and play in a window or borderless: the\n" \
    "# game's exclusive full screen cannot show it. Experimental.\n" \
    "hdr = no\n" \
    "# Paper white: how bright plain white is then, and with it the whole picture and the interface, in nits (80 to\n" \
    "# 1000). Raise it in a bright room, lower it in a dark one: text should be easy to read and not glare. The nearer\n" \
    "# it is to the peak, the less the sun and lights stand out. auto = as bright as other programs' white, 203 where\n" \
    "# the system does not say.\n" \
    "hdr_paper_white_nits = auto\n" \
    "# Peak: the brightest your monitor can show, in nits (100 to 10000); its maker or a review says it. Too high, and\n" \
    "# the sun and bright clouds lose their detail; too low, and they are dull. Many OLED monitors have 400 to 450 in\n" \
    "# one of their HDR modes and 1000 in another. auto = what the monitor says, 1000 at most, and 450 where that\n" \
    "# is not known, as mostly on Linux. Some monitors say it wrong: set it then.\n" \
    "hdr_peak_nits = auto\n"

/// The section of diagnostics.ini: the debugging key.
#define WSMOD_LIGHTING_DIAGNOSTICS_SETTINGS \
    "# yes = read other values for the light from wsmod\\lighting_tune.txt while the game runs, to work on them\n" \
    "# (lines like sun_from_sky_percent = 40)\n" \
    "debug_tune = no\n"

/// Call with the feature's section to get the light's values and the debugging key, which is off if it is not set.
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

/// Call for a line that says what the light's values are.
///
/// @param options  The settings.
/// @param text     Receives "key value, key value", cut short if there is no room.
/// @param size     Size of `text`, in bytes.
void wsmod_lighting_options_say(const WSModLightingOptions* options, char* text, size_t size);

/// Call for how the game's lights are shared out.
///
/// @param options  The settings.
/// @return It.
[[nodiscard]] WSModLightBalance wsmod_lighting_balance(const WSModLightingOptions* options);

/// Call for what is changed in the game's skies.
///
/// @param options  The settings.
/// @return It.
[[nodiscard]] WSModSkiesLook wsmod_lighting_skies(const WSModLightingOptions* options);

/// Call for what the shaders are given.
///
/// @param options    The settings.
/// @param original   Give the game's own picture instead: light, bloom, and colors cut off at white, whatever is set.
/// @param day        How much of a day it is, 0 to 1: a night's sky stays as bright as it is.
/// @param brightest  The brightest light the monitor is given, white being 1. The picture goes past white if that is
///                   more, but not with `original`.
/// @return The constants.
[[nodiscard]] WSModLightingConstants wsmod_lighting_constants(const WSModLightingOptions* options, bool original,
                                                              float day, float brightest);

/// Call for how bright things far away that glow by themselves are to be drawn. Close by such a thing has a halo, and is
/// brighter in HDR. Far away it is no bright pixels but a part of a large dim surface, which neither would take for a
/// light: so it is given the light there that it has in all close by, were it as bright as white.
///
/// @param options    The settings.
/// @param constants  What the shaders are given.
/// @param glow       How light glows outdoors.
/// @return How bright.
[[nodiscard]] WSModFarGlow wsmod_lighting_far_glow(const WSModLightingOptions* options,
                                                   const WSModLightingConstants* constants, const WSModSkiesGlow* glow);

#endif
