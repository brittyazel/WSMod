// options - the ssao feature's settings: the [ssao] section of wsmod/settings.ini. Pure C
// (host-testable).
//
// The keys, their defaults and ranges, the text a new settings.ini gets for the section, and reading the section.
// The defaults and ranges are macros so the text is built from them and cannot say something else.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SSAO_OPTIONS_H
#define WSMOD_SSAO_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// `strength` when it is not set, in percent.
#define WSMOD_SSAO_DEFAULT_STRENGTH 250
/// The smallest `strength` and `detail_strength` accepted.
#define WSMOD_SSAO_MIN_STRENGTH 0
/// The largest `strength` and `detail_strength` accepted.
#define WSMOD_SSAO_MAX_STRENGTH 400
/// `detail_strength` when it is not set, in percent.
#define WSMOD_SSAO_DEFAULT_DETAIL_STRENGTH 250
/// `direct_light_percent` when it is not set.
#define WSMOD_SSAO_DEFAULT_DIRECT_LIGHT_PERCENT 50
/// The largest `direct_light_percent` accepted.
#define WSMOD_SSAO_MAX_DIRECT_LIGHT_PERCENT 100

/// The keys of the [ssao] section, ending with a nullptr.
extern const char* const WSMOD_SSAO_KEYS[];

/// The settings read from the [ssao] section.
typedef struct {
    uint32_t strength; ///< How dark hidden places get, in percent.
    uint32_t detail_strength; ///< The second, close look's strength, in percent; 0: no second look.
    uint32_t direct_light_percent; ///< How much of the occlusion the sun's and the lamps' light gets too, in percent.
    bool half_resolution; ///< Work the occlusion out at half the screen's size.
    bool debug_show_ao; ///< Show only the occlusion.
    bool debug_log_cost; ///< Log the GPU time.
    bool debug_ao_trace; ///< Log the kinds of lighting round.
} WSModSsaoOptions;

/// The comment written above the [ssao] line in a new settings.ini.
#define WSMOD_SSAO_DESCRIPTION \
    "# On by default. Ambient occlusion: darkens creases, corners and the ground under things, which the game's\n" \
    "# lighting leaves as bright as open surfaces. It darkens the sky's light fully and the sun's and lamps' light by\n" \
    "# direct_light_percent; fog, water, particles and the interface are not touched. Cannot be on together with\n" \
    "# frame_probe.\n"

/// The text of the [ssao] section for a new settings.ini, without the [ssao] line. It reads back as
/// the defaults; a test checks that.
#define WSMOD_SSAO_DEFAULT_SETTINGS \
    "# how dark hidden places get, in percent (" WSMOD_INI_TEXT(WSMOD_SSAO_MIN_STRENGTH) "-" \
    WSMOD_INI_TEXT(WSMOD_SSAO_MAX_STRENGTH) ")\n" \
    "strength = " WSMOD_INI_TEXT(WSMOD_SSAO_DEFAULT_STRENGTH) "\n" \
    "# how much of the darkening the sun's and the lamps' light gets too, in percent (0-" \
    WSMOD_INI_TEXT(WSMOD_SSAO_MAX_DIRECT_LIGHT_PERCENT) ")\n" \
    "# the sky's light always gets all of it; 0 = the sky's light only, which is subtle in sunlight\n" \
    "direct_light_percent = " WSMOD_INI_TEXT(WSMOD_SSAO_DEFAULT_DIRECT_LIGHT_PERCENT) "\n" \
    "# how dark small detail such as grass and creases gets, in percent (" WSMOD_INI_TEXT(WSMOD_SSAO_MIN_STRENGTH) \
    "-" WSMOD_INI_TEXT(WSMOD_SSAO_MAX_STRENGTH) ")\n" \
    "# a second, close look at full size for what the wide one steps over; 0 = off, and then it costs nothing\n" \
    "detail_strength = " WSMOD_INI_TEXT(WSMOD_SSAO_DEFAULT_DETAIL_STRENGTH) "\n" \
    "# yes = work the occlusion out at half the screen's size (about a quarter of the cost), no = at full size\n" \
    "half_resolution = no\n"

/// The section of diagnostics.ini: the debugging keys, which make the game look broken or fill the log.
#define WSMOD_SSAO_DIAGNOSTICS_SETTINGS \
    "# yes = show only the occlusion, in grey, instead of the scene (to judge it)\n" \
    "debug_show_ao = no\n" \
    "# yes = log the GPU time of the occlusion every 600 lighting rounds\n" \
    "debug_log_cost = no\n" \
    "# yes = log the kinds of lighting round seen and why one went without the occlusion (to find bugs)\n" \
    "debug_ao_trace = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [ssao] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_ssao_options_read(const WSModIniSection* section, WSModSsaoOptions* out, char* err,
                                           size_t err_size);

#endif
