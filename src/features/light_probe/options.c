// options.c - reading the [light_probe] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

const char* const WSMOD_LIGHT_PROBE_KEYS[] = {"every_seconds", nullptr};

/// Starts from the default and reads the key over it if it is set.
bool wsmod_light_probe_options_read(const WSModIniSection* section, WSModLightProbeOptions* out, char* err,
                                    const size_t err_size) {
    out->every_seconds = WSMOD_LIGHT_PROBE_DEFAULT_EVERY_SECONDS;
    return wsmod_ini_section_uint(section, "every_seconds", WSMOD_LIGHT_PROBE_MIN_EVERY_SECONDS,
                                  WSMOD_LIGHT_PROBE_MAX_EVERY_SECONDS, &out->every_seconds, err, err_size);
}
