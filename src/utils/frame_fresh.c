// frame_fresh.c - whether something worked out from the scene still holds for it this frame (see frame_fresh.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "frame_fresh.h"

/// Sets fresh, clears carried.
void wsmod_frame_fresh_made(WSModFrameFresh* f) {
    f->fresh = true;
    f->carried = false;
}

/// Clears both.
void wsmod_frame_fresh_lost(WSModFrameFresh* f) {
    f->fresh = false;
    f->carried = false;
}

/// Carries fresh, then clears it.
void wsmod_frame_fresh_frame_end(WSModFrameFresh* f) {
    f->carried = f->fresh;
    f->fresh = false;
}

/// Fresh or carried.
bool wsmod_frame_fresh_followed(const WSModFrameFresh* f) {
    return f->fresh || f->carried;
}

/// Not fresh but carried; clears carried.
bool wsmod_frame_fresh_take_stale(WSModFrameFresh* f) {
    const bool stale = !f->fresh && f->carried;
    f->carried = false;
    return stale;
}
