// shadow_reach - whether the shadow a box casts can show on screen. Pure C (host-testable).
//
// While one shadow map is drawn the light has one direction, the game's own or a sky's (platform/game/sky_light): where
// a shadow can land is the space the caster's box passes through along that direction. It shows only where that is in
// the camera's view, and only near the camera: shadows fade out with the distance from it, and past some distance there
// are none. In the air, as gaps between beams of light, they can show further off, but only from some height up.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_REACH_H
#define WSMOD_SHADOW_REACH_H

/// What wsmod_shadow_reach_may_show adds to an object's box on every side, in metres.
constexpr float WSMOD_SHADOW_REACH_MARGIN_M = 1.0f;

/// Call to test a box moved along a line against a frustum: the space it passes through is out of view if it is wholly
/// outside one plane (so a space called in view may still be just outside a corner).
///
/// @param planes     The six planes, normals outwards (inside: normal . point + distance <= 0).
/// @param min        The box's smallest corner.
/// @param max        Its largest corner.
/// @param direction  The line's direction, a unit vector.
/// @param length     How far it moves: 0 for the box alone, INFINITY for no end.
/// @return Whether some of it may be in view.
[[nodiscard]] bool wsmod_shadow_reach_in_view(const float planes[6][4], const float min[3], const float max[3],
                                              const float direction[3], float length);

/// What shadows are drawn for.
typedef struct {
    float planes[6][4]; ///< The camera's frustum: normals outwards (inside: normal . point + distance <= 0).
    float eye[3]; ///< Where the camera is.
    float from_sun[3]; ///< The direction the light travels, a unit vector pointing down.
    float distance_m; ///< How far from the camera shadows have faded out, in metres; 0: not known, so no limit.
    float air_distance_m; ///< How far from it they show in the air; 0: they do not.
    float air_above; ///< And from what height of the world up.
} WSModShadowCamera;

/// Call to learn whether an object matters to the shadows on screen: whether it, or the space its shadow falls through,
/// may be both in view and near enough to the camera. The shadow is followed without end (how far below the object the
/// ground is, is not known), and the box is taken WSMOD_SHADOW_REACH_MARGIN_M larger on every side: what a character holds or a moving part
/// can reach a little past it. A box that is not one (empty, or not numbers) counts as one that may.
///
/// Past the distance of the shadows on the ground, only the part of the way counts that is high enough for the air.
///
/// It says nothing about the object itself: one in plain view, but far off, casts no shadow that shows.
///
/// @param camera  What the shadows are drawn for.
/// @param min     The object's box: its smallest corner.
/// @param max     Its largest corner.
/// @return False only if no shadow of it can show.
[[nodiscard]] bool wsmod_shadow_reach_may_show(const WSModShadowCamera* camera, const float min[3],
                                               const float max[3]);

/// Call to narrow a view along the light (the shadow map's) to what lies near a line along it: its four side planes
/// are moved in, to within `reach` of a point. The two across the light, and a side nearer already, stay.
///
/// @param planes     The view's six planes, unit normals outwards; changed.
/// @param at         The point.
/// @param direction  The light's direction, a unit vector.
/// @param reach      How far from the line through the point the sides may be, in metres.
void wsmod_shadow_reach_narrow(float planes[6][4], const float at[3], const float direction[3], float reach);

#endif
