// wind_damping - how much of the wind's movement is lost in a frame, by the frame's time. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_STEADY_WIND_WIND_DAMPING_H
#define WSMOD_STEADY_WIND_WIND_DAMPING_H

/// Call to get what is to be lost in a frame, so that as much is lost in a second at any frame rate.
///
/// @param lost_a_frame     What the game loses in each frame, whatever its time: 0 for nothing, 1 for all.
/// @param frames_a_second  The frame rate at which that is right.
/// @param frame_s          The time of this frame, in seconds.
/// @return What is to be lost in this one, from 0 to 1; what the game loses if one of the numbers makes no sense.
[[nodiscard]] float wsmod_wind_damping(float lost_a_frame, float frames_a_second, float frame_s);

#endif
