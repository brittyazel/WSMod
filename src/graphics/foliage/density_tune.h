// density_tune - debug_tune: the density from a file, to try some while the game runs
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_DENSITY_TUNE_H
#define WSMOD_FOLIAGE_DENSITY_TUNE_H

#include <stdint.h>

/// Call each frame on the main thread, when debug_tune is on: reads wsmod\foliage_density.txt when it changed.
///
/// @param now_ms           The time now, in milliseconds (GetTickCount64).
/// @param density_percent  The setting.
/// @return The number in the file, or the setting when there is no file or no number of the setting's range in it.
[[nodiscard]] uint32_t wsmod_density_tune(uint64_t now_ms, uint32_t density_percent);

#endif
