// copy_age - whether a copy of something the game draws still holds what the game's does. Pure C (host-testable).
//
// The game binds the thing to draw into it, draws, and later reads it. Binding it alone changes nothing: the game does
// that between two reads as well. A frame's end is the end of any copy, whether or not a draw was seen.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_COPY_AGE_H
#define WSMOD_COPY_AGE_H

/// What is remembered: zero it to start.
typedef struct {
    bool bound; ///< The game's draws go into it now.
    bool this_frame; ///< The copy was made in this frame,
    unsigned copied; ///< when `changes` was this.
    unsigned changes; ///< Up at each of the game's draws into it.
    unsigned version; ///< Up at each copy made: what was put into one of an earlier version is not in this one.
} WSModCopyAge;

/// Call when the game sets its targets.
///
/// @param age    What it remembers.
/// @param bound  Whether it is one of them.
void wsmod_copy_age_bound(WSModCopyAge* age, bool bound);

/// Call at each of the game's draws.
///
/// @param age  What it remembers.
void wsmod_copy_age_drawn(WSModCopyAge* age);

/// Call at the end of each frame.
///
/// @param age  What it remembers.
void wsmod_copy_age_frame_end(WSModCopyAge* age);

/// Call before the copy is used.
///
/// @param age  What it remembers.
/// @return False if it must be made again first.
[[nodiscard]] bool wsmod_copy_age_holds(const WSModCopyAge* age);

/// Call when the copy is made.
///
/// @param age  What it remembers.
void wsmod_copy_age_made(WSModCopyAge* age);

#endif
