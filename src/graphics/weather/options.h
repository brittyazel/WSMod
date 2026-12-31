// options - the weather feature's settings: the [weather] section. Pure C (host-testable).
//
// The debugging keys, the text the settings files get for the section, reading it, and how rain looks: values fixed
// here, which debug_tune's file can change while the game runs.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_WEATHER_OPTIONS_H
#define WSMOD_WEATHER_OPTIONS_H

#include "weather_effects/rain_fall.h"

#include "../../utils/ini.h"

#include <stddef.h>

/// The keys of the [weather] section, ending with a nullptr.
extern const char* const WSMOD_WEATHER_KEYS[];

/// The settings.
typedef struct {
    WSModRainLook look;
    bool debug_tune; ///< Read the look from wsmod\weather_tune.txt while the game runs.
    bool debug_log_cost; ///< Log the GPU time.
} WSModWeatherOptions;

/// The comment written above the [weather] line in a new settings.ini.
#define WSMOD_WEATHER_DESCRIPTION \
    "# Off by default. A trial: rain and gray skies in Galeras. It rains when the file wsmod\\weather.txt in the\n" \
    "# game folder says so: rain, clouds, or clear, then how much in percent and in how many seconds it comes, as\n" \
    "# rain 50 20. Roofs do not keep the rain out yet. Creating the file wsmod\\weather_off turns it off while the\n" \
    "# game runs. Only what you see changes; the server is told nothing.\n"

/// The text of the [weather] section for a new settings.ini, without the [weather] line.
#define WSMOD_WEATHER_DEFAULT_SETTINGS ""

/// The section of diagnostics.ini: the debugging keys.
#define WSMOD_WEATHER_DIAGNOSTICS_SETTINGS \
    "# yes = read how rain looks from wsmod\\weather_tune.txt while the game runs: drops, opacity_percent, width_mm,\n" \
    "# length_cm, speed_dm, slant_percent, near_dm, light_percent, splashes, splash_mm, splash_percent\n" \
    "debug_tune = no\n" \
    "# yes = log the GPU time of the rain every 10 seconds\n" \
    "debug_log_cost = no\n"

/// Call with the feature's section to get its settings.
///
/// @param section   The [weather] section.
/// @param out       Receives the settings, the look as it is fixed here.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_weather_options_read(const WSModIniSection* section, WSModWeatherOptions* out, char* err,
                                              size_t err_size);

/// Call with the text of debug_tune's file, `key = value` lines, to get the look it asks for.
///
/// @param text      The text; empty for the fixed look.
/// @param look      Receives the look, with the fixed values for keys it does not set; left as it was on failure.
/// @param err       Receives a one-line message if the text is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong or a key is not known.
[[nodiscard]] bool wsmod_weather_look_read(const char* text, WSModRainLook* look, char* err, size_t err_size);

#endif
