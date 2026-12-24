// shade - more of the sky's light where the sun does not reach
//
// One light cannot be right for both: what is bright enough under trees blows out the ground beside them. So lighting
// makes the sky's light stronger everywhere, and shadows takes as much away again where the sun shines, through the
// ambient-occlusion slot of the G-buffer's copy (lighting_gbuffer), which ssao has the game's lighting read. It takes
// all three: if shadows or ssao is off, no one may do its part. They agree here on how much, in one place. Pure C
// (host-testable); every call is on the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_SHADE_H
#define WSMOD_D3D11_SHADE_H

#include <stdint.h>

/// Who has to do its part besides lighting.
typedef enum {
    WSMOD_SHADE_SHADOWS, ///< Takes the extra light away where the sun shines.
    WSMOD_SHADE_OCCLUSION, ///< Has the game's lighting read what is taken away.
    WSMOD_SHADE_PARTS,
} WSModShadePart;

/// Call to say how many times as strong the sky's light is to be in the shade.
///
/// @param times  It, 1 or more; 1: as it is.
void wsmod_shade_ask(float times);

/// Call each time a part is ready to be done for the scene.
///
/// @param part    Which.
/// @param now_ms  The time (GetTickCount64).
void wsmod_shade_ready(WSModShadePart part, uint64_t now_ms);

/// Call to learn how many times as strong the sky's light is now.
///
/// @param now_ms  The time (GetTickCount64).
/// @return What was asked for, or 1 while a part has not been ready for a moment.
[[nodiscard]] float wsmod_shade_times(uint64_t now_ms);

#endif
