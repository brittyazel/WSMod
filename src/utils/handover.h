// handover - from the setting sun to the moon, or any other leap of the light
//
// The sun goes down on one side while the moon stands on another: followed at once, every shadow would leap. So while
// the direction wanted is far from the one shadows are cast by, that one stays and its light goes out; in the dark the
// new one is taken, and its light comes up. A light that only moves on is followed as it goes.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_HANDOVER_H
#define WSMOD_HANDOVER_H

/// How long the light takes to go out, and as long again to come up.
#define WSMOD_HANDOVER_SECONDS 4.0f

/// Where a handover stands. Starts zeroed.
typedef struct {
    bool begun; ///< There is a direction.
    float to_light[3]; ///< The direction shadows are cast by now.
    float up; ///< How far the light has come up, 0 to 1, evenly with time.
} WSModHandover;

/// Call once a frame.
///
/// @param handover  Where it stands; to_light is the direction to use.
/// @param wanted    The direction to the sun or moon now, a unit vector.
/// @param seconds   The time since the last call.
/// @return How much of its light there is, 0 to 1.
[[nodiscard]] float wsmod_handover_step(WSModHandover* handover, const float wanted[3], float seconds);

#endif
