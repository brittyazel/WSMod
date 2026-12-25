// wall_guard - leaves out plants that come out of a wall
//
// The game places its plants by the ground's texture only. Ground goes on under buildings, so some take root behind a
// wall, and at a raised density many come out through it. Here the main thread notes the solid things over a square of
// ground as the job that grows its plants is started, and holds on to them. The job, on a worker thread, has each of
// their triangles mark the plants that come out of it (solid_shape, wall_sweep), and those are shrunk to nothing
// before the mesh is made. What was held is let go when the job is over or stopped.
//
// Measured in the game around Thayd (2026-12-23): 3.6 ms for a square near buildings, on a worker, and once each time
// it is grown.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_WALL_GUARD_H
#define WSMOD_FOLIAGE_WALL_GUARD_H

#include <stdint.h>

/// Call once at start-up: checks the game's code and hooks the end of a square's job. If the code is not the build this
/// knows, it logs that and the functions below do nothing.
void wsmod_wall_guard_start();

/// Call on the main thread before a square's job is started: there is a result for it to use.
///
/// @param square  The square of ground.
void wsmod_wall_guard_starting(const uint8_t* square);

/// Call on the main thread when a square's job was not started after all.
///
/// @param square  The square.
void wsmod_wall_guard_stopped(const uint8_t* square);

/// Call on the worker thread when a job has placed its plants.
///
/// @param result  The job's result.
void wsmod_wall_guard_placed(uint8_t* result);

/// Call each frame on the main thread, while no square is grown if `on` changes.
///
/// @param on         True to leave out plants of the squares started from now on.
/// @param now_ms     The time now, in milliseconds (GetTickCount64).
/// @param log_counts  True to log every 10 seconds how many were left out, and how long it took.
void wsmod_wall_guard_frame(bool on, uint64_t now_ms, bool log_counts);

#endif
