// reuse_rule - in which frames the shadow map drawn for the last one is used again. Pure C (host-testable).
//
// The sun does not move, and the game places its shadow map in the world, so the last frame's map is as right for this
// frame, but for what moved since, and for what the camera sees now and did not then: what casts no shadow into the
// view is left out of the map as it is drawn (utils/shadow_reach). So the map is drawn every second frame, and also:
//   - when the last one is older than WSMOD_SHADOW_REUSE_MAX_AGE_MS: at a low frame rate a moving shadow drawn every
//     second frame would be seen to step;
//   - when the camera turned or moved far since, or its field of view changed: a shadow at the screen's edge would be
//     missing for a frame.
// Every fourth frame was tried too: it gave only a third as much again, and moving shadows would lag further behind.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_REUSE_RULE_H
#define WSMOD_SHADOW_REUSE_RULE_H

/// The oldest map used again, in milliseconds: below about 45 frames a second each frame draws its own.
#define WSMOD_SHADOW_REUSE_MAX_AGE_MS 22.0
/// The most the camera may have turned since the map was drawn, in degrees (at 75 frames a second, 225 a second).
#define WSMOD_SHADOW_REUSE_MAX_TURN_DEGREES 3.0f
/// The most it may have moved, in metres: more than a mount's gallop in a frame, less than a teleport.
#define WSMOD_SHADOW_REUSE_MAX_MOVE_M 1.0f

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
    WSMOD_SHADOW_DRAWN_TOO_OLD, ///< Drawn: the last one is too old.
    WSMOD_SHADOW_DRAWN_CAMERA, ///< Drawn: the camera turned, moved or changed too much.
    WSMOD_SHADOW_REUSE_ANSWERS,
} WSModShadowReuseAnswer;

/// What is remembered from frame to frame: zero it to start.
typedef struct {
    bool drawn; ///< A map was drawn, at `drawn_ms` for `camera`.
    bool reused; ///< It was used again already.
    double drawn_ms;
    WSModShadowReuseCamera camera;
} WSModShadowReuse;

/// Call once a frame, before the map would be drawn; do as it says, since it remembers its answer.
///
/// @param reuse   What it remembers.
/// @param camera  This frame's camera.
/// @param now_ms  The time now, in milliseconds.
/// @param kept    Whether the last map is still there to use.
/// @return What to do.
[[nodiscard]] WSModShadowReuseAnswer wsmod_shadow_reuse_step(WSModShadowReuse* reuse,
                                                             const WSModShadowReuseCamera* camera, double now_ms,
                                                             bool kept);

#endif
