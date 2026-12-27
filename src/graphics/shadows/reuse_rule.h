// reuse_rule - in which frames the shadow map drawn for the last one is used again. Pure C (host-testable).
//
// The light is turned only as a new map is drawn, if at all (platform/game/sky_light), and the game places its shadow
// map in the world, so the last frame's map is as right for this frame, but for what moved since, and for what the
// camera sees now and did not then: what casts no shadow into the view is left out of the map as it is drawn
// (utils/shadow_reach). So the map is drawn every second frame, and also when the camera leapt since, to another view
// or place, or its field of view changed: the shadows would be missing for a frame. In a turn only those at the
// screen's edge could be, for one frame, and in the game none were seen to. (Until 2026-12-26 a turn of 3 degrees drew
// the map: a fast one drew it in nearly every frame, and what moves had a second shadow from a scenery map up to 11
// frames old.) The scenery map (shadow_characters) is drawn only in the frames that use the map again, so while the
// camera leaps on and on one of those comes now and then all the same.
// At any frame rate: what moves has its shadow a frame late, 3 cm for a walk at 50 frames a second and 20 for a run at
// 30. (Until 2026-12-25 each frame below 45 a second drew its own map. That was from before the characters near the
// player had a map of their own, drawn every frame.)
// Every fourth frame was tried too: it gave only a third as much again, and moving shadows would lag further behind.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_REUSE_RULE_H
#define WSMOD_SHADOW_REUSE_RULE_H

/// The most the camera may have turned since the map was drawn, in degrees: more than in all but the fastest turns (at
/// 30 frames a second, 600 a second), less than most cuts to another view.
#define WSMOD_SHADOW_REUSE_MAX_TURN_DEGREES 20.0f
/// The most it may have moved, in metres: more than a mount's gallop in a frame, less than a teleport.
#define WSMOD_SHADOW_REUSE_MAX_MOVE_M 1.0f
/// The most frames in a row that draw the map for the camera's sake; the next one uses it again.
#define WSMOD_SHADOW_REUSE_MOST_FOR_CAMERA 10

/// The camera of a frame.
typedef struct {
    float along[3]; ///< Its axis along the view, a unit vector in the world (either way, but always the same).
    float eye[3]; ///< Where it is, in the world.
    float projection[2]; ///< Its projection's two scales (the field of view).
} WSModShadowReuseCamera;

/// What is done in a frame, and why.
typedef enum {
    WSMOD_SHADOW_REUSED, ///< The last map is used again.
    WSMOD_SHADOW_DRAWN_IN_TURN, ///< Drawn: the last frame used one again, or there is none to use.
    WSMOD_SHADOW_DRAWN_CAMERA, ///< Drawn: the camera turned, moved or changed too much.
    WSMOD_SHADOW_REUSE_ANSWERS,
} WSModShadowReuseAnswer;

/// What is remembered from frame to frame: zero it to start.
typedef struct {
    bool drawn; ///< A map was drawn, for `camera`.
    bool reused; ///< It was used again already.
    unsigned for_camera; ///< How many frames in a row drew it for the camera's sake.
    WSModShadowReuseCamera camera;
} WSModShadowReuse;

/// Call once a frame, before the map would be drawn; do as it says, since it remembers its answer.
///
/// @param reuse   What it remembers.
/// @param camera  This frame's camera.
/// @param kept    Whether the last map is still there to use.
/// @return What to do.
[[nodiscard]] WSModShadowReuseAnswer wsmod_reuse_rule_step(WSModShadowReuse* reuse,
                                                             const WSModShadowReuseCamera* camera, bool kept);

#endif
