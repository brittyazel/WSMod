// options.c - reading the [frame_probe] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_FRAME_PROBE_KEYS[] = {"frames", "detail", nullptr};

/// Starts from the defaults and reads the keys that are set.
bool wsmod_frame_probe_options_read(const WSModIniSection* section, WSModFrameProbeOptions* out, char* err,
                                    const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->frames = WSMOD_FRAME_PROBE_DEFAULT_FRAMES;
    return wsmod_ini_section_uint(section, "frames", WSMOD_FRAME_PROBE_MIN_FRAMES, WSMOD_FRAME_PROBE_MAX_FRAMES,
                                  &out->frames, err, err_size) &&
        wsmod_ini_section_flag(section, "detail", &out->detail, err, err_size);
}
