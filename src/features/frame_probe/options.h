// options - the frame_probe feature's settings: the [frame_probe] section of wsmod/diagnostics.ini. Pure C
// (host-testable).
//
// The keys, their defaults and ranges, the text a new diagnostics.ini gets for the section, and reading the section.
// The defaults and ranges are macros so the text is built from them and cannot say something else.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FRAME_PROBE_OPTIONS_H
#define WSMOD_FRAME_PROBE_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// `frames` when it is not set.
#define WSMOD_FRAME_PROBE_DEFAULT_FRAMES 1
/// The smallest `frames` accepted.
#define WSMOD_FRAME_PROBE_MIN_FRAMES 1
/// The largest `frames` accepted.
#define WSMOD_FRAME_PROBE_MAX_FRAMES 8

/// The keys of the [frame_probe] section, ending with a nullptr.
extern const char* const WSMOD_FRAME_PROBE_KEYS[];

/// The settings read from the [frame_probe] section.
typedef struct {
    uint32_t frames; ///< How many frames in a row to log each time the trigger file is created.
    bool detail; ///< Also log, once per pass, every pixel shader texture and sampler its first draw uses.
} WSModFrameProbeOptions;

/// The comment written above the [frame_probe] line in a new diagnostics.ini.
#define WSMOD_FRAME_PROBE_DESCRIPTION \
    "# Off by default. A diagnostic for changing how the game renders: logs every render target and shader the\n" \
    "# game makes, and, when the file wsmod\\capture_frame is created in the game folder, every draw, clear, " \
    "and copy\n" \
    "# of the next frame. tools/frame_map.py turns that into a readable list of passes. Changes nothing on screen.\n"

/// The text of the [frame_probe] section for a new diagnostics.ini, without the [frame_probe] line. It reads back as
/// the defaults; a test checks that.
#define WSMOD_FRAME_PROBE_DEFAULT_SETTINGS \
    "# how many frames in a row to log each time the file is created (" \
    WSMOD_INI_TEXT(WSMOD_FRAME_PROBE_MIN_FRAMES) "-" WSMOD_INI_TEXT(WSMOD_FRAME_PROBE_MAX_FRAMES) ")\n" \
    "frames = " WSMOD_INI_TEXT(WSMOD_FRAME_PROBE_DEFAULT_FRAMES) "\n" \
    "# yes = also log, for the first draw of each pass, every texture and sampler its pixel shader reads: size,\n" \
    "# format, the mips the view shows, filter, anisotropy, and LOD bias (many more lines)\n" \
    "detail = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [frame_probe] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_frame_probe_options_read(const WSModIniSection* section, WSModFrameProbeOptions* out,
                                                  char* err, size_t err_size);

#endif
