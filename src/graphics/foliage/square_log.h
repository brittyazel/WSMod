// square_log - debug_log_squares: how many squares of plants the game grows, how big they are, how long they take on a
// worker, and what starting them and handing them to the graphics card takes the main thread
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_SQUARE_LOG_H
#define WSMOD_FOLIAGE_SQUARE_LOG_H

#include <stdint.h>

/// Call once at start-up, when debug_log_squares is on: hooks the job that grows a square's plants (FUN_140381970), to
/// time it and look at what it made. Logs why if it cannot.
void wsmod_square_log_start();

/// Call on the main thread before the game looks after a square (FUN_140381300).
///
/// @return What wsmod_square_log_looked_after takes: 0 while nothing is timed.
[[nodiscard]] int64_t wsmod_square_log_look();

/// Call after it.
///
/// @param since        What wsmod_square_log_look gave.
/// @param started      The square's job was started.
/// @param handed_over  Or its job was done, and its plants were handed to the graphics card. (Neither: it waits.)
void wsmod_square_log_looked_after(int64_t since, bool started, bool handed_over);

/// Call each frame on the main thread: logs the counts every 10 seconds, if any square was grown.
///
/// @param now_ms  The time now, in milliseconds (GetTickCount64).
void wsmod_square_log_frame(uint64_t now_ms);

#endif
