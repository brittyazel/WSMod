// near_characters - where the characters drawn into the shadow map are, and which are near the player
//
// Redrawing every character into the character map cost the shadow pass about half again its GPU time, so only the
// characters near the player are drawn into it. Each character's draw into the map skins its vertices with the bone
// palette in its vertex shader's cb2 (from row 2, three rows a bone: position = bone . (vertex / 1024, 1)), then takes
// them to the map's clip space with its cb0 rows 0-3 (ModelVS, read from its bytecode). Bone 0's translation is
// where the character stands, so cb0 . (that, 1) is its place in the map: uv and depth. The lighting's cb1 rows 11-13
// take view-space metres to the same uv and depth, so their inverse takes the character to view space, where the
// player is the body at the middle of the screen, nearest the camera. Pure, so it is tested on the
// host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_NEAR_CHARACTERS_H
#define WSMOD_NEAR_CHARACTERS_H

#include <stddef.h>

#define WSMOD_NEAR_CHARACTERS_LATERAL_M 1.5f // the player is at most this far to either side of the screen's middle
// the player is at most this far above or below the screen's middle (the camera looks at its head, its first bone
// is at its feet or hips; the tallest are about 3 m)
#define WSMOD_NEAR_CHARACTERS_VERTICAL_M 3.0f

/// Where a character's draw into the shadow map puts it, in the camera's view space (metres; -z is ahead).
///
/// @param light  The draw's vertex-shader cb0 rows 0-3 (its matrix to the map's clip space).
/// @param bone   Its cb2 rows 2-4 (the first bone of its palette).
/// @param rows   The lighting's cb1 rows 11-14 (rows 11-13 used).
/// @param view   Receives the position.
/// @return False if it cannot be told (a degenerate matrix, or a point at infinity).
[[nodiscard]] bool wsmod_near_characters_view(const float light[4][4], const float bone[3][4], const float rows[4][4],
                                              float view[3]);

/// Which of the bodies is the player's: of those at most WSMOD_NEAR_CHARACTERS_LATERAL_M to either side of the
/// screen's middle, at most WSMOD_NEAR_CHARACTERS_VERTICAL_M above or below it, and not behind the camera (z below
/// 1 m), the nearest the camera. A third-person camera looks at the player, so the player is there; something else is
/// only there nearer the camera while it walks across. (Only the side-to-side limit let a creature low on the screen,
/// between the camera and the player, be taken for it.)
///
/// @param views  The bodies' view-space positions.
/// @param count  How many.
/// @return The player's index, or -1 if none is on the line.
[[nodiscard]] int wsmod_near_characters_player(const float (*views)[3], size_t count);

/// Whether the shadow of something at `view` passes `centre` at most `radius_m` away: how far apart the two are across
/// the sun's rays. How far along them does not count: the head of something tall casts its shadow metres from its feet.
///
/// @param view      Where it is, in view-space metres.
/// @param centre    The centre, in view-space metres.
/// @param sunward   The direction to the sun in view space, of any length but 0 (the lighting's depth row, cb1 row 13).
/// @param radius_m  The radius, in metres.
/// @return True if it passes that near or nearer; false too if a value is not a number.
[[nodiscard]] bool wsmod_near_characters_shades(const float view[3], const float centre[3], const float sunward[3],
                                                float radius_m);

#endif
