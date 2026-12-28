// grid_age.c - see grid_age.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "grid_age.h"

/// Frames further apart than this, in milliseconds, have a pause between them.
static constexpr uint64_t PAUSE_MS = 1000;

/// The limit itself still counts as lately.
bool wsmod_seen_lately(const uint64_t now_ms, const uint64_t seen_ms) {
    return now_ms - seen_ms <= WSMOD_SEEN_LATELY_MS;
}

/// Times the frames without one.
WSModGridNews wsmod_grid_watch_step(WSModGridWatch* watch, const uint64_t now_ms, const bool good) {
    const bool paused = now_ms - watch->last_ms > PAUSE_MS;
    watch->last_ms = now_ms;
    if (good) {
        const bool was_stopped = watch->stopped;
        watch->missing = false;
        watch->stopped = false;
        return was_stopped ? WSMOD_GRID_BACK : WSMOD_GRID_NOTHING_NEW;
    }
    if (!watch->missing || paused) {
        watch->missing = true;
        watch->missed_since_ms = now_ms;
    }
    if (watch->stopped || now_ms - watch->missed_since_ms < WSMOD_GRID_MISSED_MS) {
        return WSMOD_GRID_NOTHING_NEW;
    }
    watch->stopped = true;
    return WSMOD_GRID_STOPPED;
}
