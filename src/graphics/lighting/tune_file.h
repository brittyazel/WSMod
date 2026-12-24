// tune_file - debug_tune: the settings from a file, to try some while the game runs
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_TUNE_FILE_H
#define WSMOD_LIGHTING_TUNE_FILE_H

#include "options.h"

#include <stdint.h>

/// Call once a frame, when debug_tune is on: reads wsmod\lighting_tune.txt a few times a second. It has the keys of the
/// [lighting] section, a line each; what it does not have is as in the settings. A mistake in it is logged, once.
///
/// @param now_ms    The time now, in milliseconds (GetTickCount64).
/// @param settings  The settings.
/// @param options   Receives the settings with the file's in place of them (the settings without a file).
/// @return True if `options` is not what it was at the last call.
[[nodiscard]] bool wsmod_lighting_tune(uint64_t now_ms, const WSModLightingOptions* settings,
                                       WSModLightingOptions* options);

#endif
