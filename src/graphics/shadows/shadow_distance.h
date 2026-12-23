// shadow_distance - how far from the camera shadows show. Pure C (host-testable).
//
// The game draws its shadow map, 4096 texels at most, over 218 m of ground, but fades its shadows out by 45 m. Showing
// them further takes no more texels: what is there is in the map already, as sharp as the rest. So the distance is the
// one setting, and the sharpness stays the game's (about 5 cm a texel; what is near the player has finer maps of its
// own). It ends where the map does: that is placed further ahead of the camera than behind it, so its nearest side is
// 50 to 75 m away, by which way the camera looks.
//
// Everything here is on the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_DISTANCE_H
#define WSMOD_SHADOW_DISTANCE_H

/// How far the game's own shadows show, rounded up: they never show less far.
constexpr float WSMOD_SHADOW_DISTANCE_GAME_M = 46.0f;

/// Call to learn how far shadows can show with a map.
///
/// @param to_clip   The matrix from the world to the map's clip space (row vectors, no perspective).
/// @param eye       Where the camera is.
/// @param wanted_m  How far they should.
/// @return The distance, in steps of 2 m so that it holds still while the map moves a little: at least the game's, and
///         no further than 90% of the way to the map's nearest side; 0 if the matrix is not such a one.
[[nodiscard]] float wsmod_shadow_distance_in(const float to_clip[4][4], const float eye[3], float wanted_m);

/// Call from the feature's apply with the setting.
///
/// @param wanted_m  The distance wanted, in metres.
void wsmod_shadow_distance_want(float wanted_m);

/// Call each time the game's map is drawn, with what it is drawn for: works out how far its shadows show.
///
/// @param to_clip  As wsmod_shadow_distance_in has it.
/// @param eye      Where the camera is.
void wsmod_shadow_distance_map_drawn(const float to_clip[4][4], const float eye[3]);

/// Call to learn how far the last map's shadows show.
///
/// @return The distance in metres; 0 when it is not known: the game's own.
[[nodiscard]] float wsmod_shadow_distance();

#endif
