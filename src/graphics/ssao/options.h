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
/// The smallest `strength` accepted.
#define WSMOD_SSAO_MIN_STRENGTH 0
/// The largest `strength` accepted.
#define WSMOD_SSAO_MAX_STRENGTH 400
/// How much of the occlusion the sun's and the lamps' light gets too, in percent; the sky's gets all of it. Not a
/// setting: it belongs with how strong lighting makes the sun and how dark shadows are.
#define WSMOD_SSAO_DIRECT_LIGHT_PERCENT 20

/// The keys of the [ssao] section, ending with a nullptr.
extern const char* const WSMOD_SSAO_KEYS[];

/// The settings read from the [ssao] section.
typedef struct {
    uint32_t strength; ///< How dark hidden places get, in percent.
    bool debug_show_ao; ///< Show only the occlusion.
    bool debug_log_cost; ///< Log the GPU time.
} WSModSsaoOptions;

/// The comment written above the [ssao] line in a new settings.ini.
#define WSMOD_SSAO_DESCRIPTION \
    "# On by default. Ambient occlusion: darkens creases, corners, and the ground under things, which the game's\n" \
    "# lighting leaves as bright as open surfaces. It darkens the sky's light fully and the sun's and lamps' light\n" \
    "# a little; fog, water, particles, and the interface are not touched.\n"

/// The text of the [ssao] section for a new settings.ini, without the [ssao] line. It reads back as
/// the defaults; a test checks that.
#define WSMOD_SSAO_DEFAULT_SETTINGS \
    "# how dark hidden places get, in percent (" WSMOD_INI_TEXT(WSMOD_SSAO_MIN_STRENGTH) "-" \
    WSMOD_INI_TEXT(WSMOD_SSAO_MAX_STRENGTH) "): " WSMOD_INI_TEXT(WSMOD_SSAO_DEFAULT_STRENGTH) \
    " is the look that was chosen\n" \
    "strength = " WSMOD_INI_TEXT(WSMOD_SSAO_DEFAULT_STRENGTH) "\n"

/// The section of diagnostics.ini: the debugging keys, which make the game look broken or fill the log.
#define WSMOD_SSAO_DIAGNOSTICS_SETTINGS \
    "# yes = show only the occlusion, in gray, instead of the scene (to judge it)\n" \
    "debug_show_ao = no\n" \
    "# yes = log the GPU time of the occlusion every 10 seconds\n" \
    "debug_log_cost = no\n"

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
