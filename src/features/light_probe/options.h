// options - the light_probe feature's settings: the [light_probe] section of wsmod/diagnostics.ini. Pure C
// (host-testable).
//
// The keys, their defaults and ranges, the text a new diagnostics.ini gets for the section, and reading the section.
// The defaults and ranges are macros so the text is built from them and cannot say something else.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHT_PROBE_OPTIONS_H
#define WSMOD_LIGHT_PROBE_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// `every_seconds` when it is not set.
#define WSMOD_LIGHT_PROBE_DEFAULT_EVERY_SECONDS 10
/// The smallest `every_seconds` accepted.
#define WSMOD_LIGHT_PROBE_MIN_EVERY_SECONDS 1
/// The largest `every_seconds` accepted.
#define WSMOD_LIGHT_PROBE_MAX_EVERY_SECONDS 600

/// The keys of the [light_probe] section, ending with a nullptr.
extern const char* const WSMOD_LIGHT_PROBE_KEYS[];

/// The settings read from the [light_probe] section.
typedef struct {
    uint32_t every_seconds; ///< How often one frame's lighting is logged.
} WSModLightProbeOptions;

/// The comment written above the [light_probe] line in a new diagnostics.ini.
#define WSMOD_LIGHT_PROBE_DESCRIPTION \
    "# Off by default. A diagnostic: writes to wsmod.log how the game lights the scene: the colour and direction\n" \
    "# of the sun, the sky's light, lamps, the last colour pass, and how long the graphics card takes for each.\n" \
    "# Changes nothing in the picture; the file wsmod\\light_snapshot has a frame logged at once.\n"

/// The text of the [light_probe] section for a new diagnostics.ini, without the [light_probe] line. It reads back as
/// the defaults; a test checks that.
#define WSMOD_LIGHT_PROBE_DEFAULT_SETTINGS \
    "# how often a frame's lighting is logged, in seconds (" WSMOD_INI_TEXT(WSMOD_LIGHT_PROBE_MIN_EVERY_SECONDS) "-" \
    WSMOD_INI_TEXT(WSMOD_LIGHT_PROBE_MAX_EVERY_SECONDS) ")\n" \
    "every_seconds = " WSMOD_INI_TEXT(WSMOD_LIGHT_PROBE_DEFAULT_EVERY_SECONDS) "\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [light_probe] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_light_probe_options_read(const WSModIniSection* section, WSModLightProbeOptions* out,
                                                  char* err, size_t err_size);

#endif
