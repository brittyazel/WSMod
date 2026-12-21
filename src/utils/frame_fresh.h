// frame_fresh.h - whether something worked out from the scene still holds for it this frame
//
// A feature works something out from the game's scene (ssao's occlusion, the shadow filter's shadow) and reuses it
// until the game changes the scene, or the frame ends. The frame's end is a backstop: it also keeps what "fresh"
// would have been without it ("carried"), so a feature can count the times only the backstop made it work the
// result out again, which would otherwise have read an earlier frame's. Lives in src/utils/, so it depends on nothing
// else in the project.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FRAME_FRESH_H
#define WSMOD_FRAME_FRESH_H

/// A result's freshness: zero it to start (not fresh).
typedef struct {
    bool fresh; ///< Worked out from the scene as it is now, this frame.
    bool carried; ///< What `fresh` would still be if the frame's end had not cleared it.
} WSModFrameFresh;

/// The result was just worked out: it is fresh, and nothing is carried.
///
/// @param f  The result's freshness.
void wsmod_frame_fresh_made(WSModFrameFresh* f);

/// The game changed what the result was worked out from (or the result's resources were remade): neither fresh nor
/// carried.
///
/// @param f  The result's freshness.
void wsmod_frame_fresh_lost(WSModFrameFresh* f);

/// The frame ended (before Present): the result is no longer fresh, and whether it was is carried.
///
/// @param f  The result's freshness.
void wsmod_frame_fresh_frame_end(WSModFrameFresh* f);

/// Whether changes to the scene still matter to the result: it is fresh, or carried. A feature that follows the
/// game's draws to see whether they change the scene can skip that work while this is false.
///
/// @param f  The result's freshness.
/// @return True if fresh or carried.
[[nodiscard]] bool wsmod_frame_fresh_followed(const WSModFrameFresh* f);

/// Call where the result is used, before working it out again if it is not fresh: whether only the frame's end made
/// it stale (it is not fresh, but carried). Clears what is carried.
///
/// @param f  The result's freshness.
/// @return True if, without the frame's end, the result would have been reused from an earlier frame.
[[nodiscard]] bool wsmod_frame_fresh_take_stale(WSModFrameFresh* f);

#endif
