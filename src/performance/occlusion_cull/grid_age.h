// grid_age - how old a depth grid may be, and noticing when none has been good enough for a while. Pure C
// (host-testable).
//
// A grid comes back from the GPU a few frames after its depth was drawn. The camera's own movement since then is worked
// out (occlusion_map), so only what moved in the world counts against an old one, and that goes by time, not by frames.
// If none is good enough for seconds on end, everything hidden is drawn: nothing looks wrong, so the log has to say it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_OCCLUSION_CULL_GRID_AGE_H
#define WSMOD_OCCLUSION_CULL_GRID_AGE_H

#include <stdint.h>

/// What was seen longer ago than this, in milliseconds, is not gone by: things have moved, and across a loading screen
/// it may be of another place, which the world's renders alone do not tell.
constexpr uint64_t WSMOD_SEEN_LATELY_MS = 200;
/// Without a good grid for this long, in milliseconds, culling counts as stopped.
constexpr uint64_t WSMOD_GRID_MISSED_MS = 5000;

/// Whether something was seen lately enough.
///
/// @param now_ms   The time now, in milliseconds.
/// @param seen_ms  When it was seen.
/// @return True if so.
[[nodiscard]] bool wsmod_seen_lately(uint64_t now_ms, uint64_t seen_ms);

/// What is remembered from frame to frame: zero it to start.
typedef struct {
    uint64_t last_ms; ///< The frame before.
    uint64_t missed_since_ms; ///< The first frame of those without a good grid, while `missing`.
    bool missing;
    bool stopped; ///< It was said that culling stopped.
} WSModGridWatch;

/// What there is to say.
typedef enum {
    WSMOD_GRID_NOTHING_NEW,
    WSMOD_GRID_STOPPED, ///< No good grid for WSMOD_GRID_MISSED_MS.
    WSMOD_GRID_BACK, ///< There is one again.
} WSModGridNews;

/// Call once for each frame that wants a grid.
///
/// @param watch   What it remembers.
/// @param now_ms  The time now, in milliseconds. After a pause (a loading screen) the wait starts afresh.
/// @param good    Whether this frame had one.
/// @return What there is to say: each once.
[[nodiscard]] WSModGridNews wsmod_grid_watch_step(WSModGridWatch* watch, uint64_t now_ms, bool good);

#endif
