// wind_damping.c - see wind_damping.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "wind_damping.h"

#include <math.h>

/// What is kept of a movement is multiplied frame by frame, so over a part of a frame it is a power of it.
float wsmod_wind_damping(const float lost_a_frame, const float frames_a_second, const float frame_s) {
    const bool sensible = lost_a_frame >= 0.0f && lost_a_frame < 1.0f && frames_a_second > 0.0f && frame_s >= 0.0f;
    if (!sensible) {
        return lost_a_frame;
    }
    const float kept_a_frame = 1.0f - lost_a_frame;
    const float frames = frame_s * frames_a_second;
    return 1.0f - powf(kept_a_frame, frames);
}
