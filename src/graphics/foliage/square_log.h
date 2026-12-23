// square_log - debug_log_squares: how many squares of plants the game grows, how big they are and how long they take
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_SQUARE_LOG_H
#define WSMOD_FOLIAGE_SQUARE_LOG_H

#include <stdint.h>

/// Call once at start-up, when debug_log_squares is on: hooks the job that grows a square's plants (FUN_140381970), to
/// time it and look at what it made. Logs why if it cannot.
void wsmod_square_log_start();

/// Call each frame on the main thread: logs the counts every 10 seconds, if any square was grown.
///
/// @param now_ms  The time now, in milliseconds (GetTickCount64).
void wsmod_square_log_frame(uint64_t now_ms);

#endif
