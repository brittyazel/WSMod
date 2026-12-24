// reuse_rule - in which frames the shadow map drawn for the last one is used again. Pure C (host-testable).
//
// The light is turned only as a new map is drawn, if at all (platform/game/sky_light), and the game places its shadow
// map in the world, so the last frame's map is as right for this frame, but for what moved since, and for what the
// camera sees now and did not then: what casts no shadow into the view is left out of the map as it is drawn
// (utils/shadow_reach). So the map is drawn every second frame, and also:
//   - when the last one is older than WSMOD_SHADOW_REUSE_MAX_AGE_MS: at a low frame rate a moving shadow drawn every
//     second frame would be seen to step;
//   - when the camera turned or moved far since, or its field of view changed: a shadow at the screen's edge would be
//     missing for a frame.
// The scenery map is drawn only in the frames that use the map again, so one may be wanted all the same (scenery_age):
// then an old map is used again too, and in the end one the camera turned from.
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
    WSMOD_SHADOW_REUSED_AS_WISHED, ///< The same, only because it was wished for.
    WSMOD_SHADOW_DRAWN_IN_TURN, ///< Drawn: the last frame used one again, or there is none to use.
    WSMOD_SHADOW_DRAWN_TOO_OLD, ///< Drawn: the last one is too old.
    WSMOD_SHADOW_DRAWN_CAMERA, ///< Drawn: the camera turned, moved or changed too much.
    WSMOD_SHADOW_REUSE_ANSWERS,
} WSModShadowReuseAnswer;

/// How much a frame that uses the last map again is wished for.
typedef enum {
    WSMOD_SHADOW_REUSE_AS_USUAL,
    WSMOD_SHADOW_REUSE_WANTED, ///< Also if the map is too old.
    WSMOD_SHADOW_REUSE_NEEDED, ///< Also if the camera turned, moved or changed too much.
} WSModShadowReuseWish;

/// What is remembered from frame to frame: zero it to start.
typedef struct {
    bool drawn; ///< A map was drawn, at `drawn_ms` for `camera`.
    bool reused; ///< It was used again already.
    double drawn_ms;
    unsigned too_old; ///< Up for each frame whose map was too old to use, down for each whose was not.
    bool slow; ///< The frame rate has been too low for a while: too_old went all the way up, and not yet all down.
    WSModShadowReuseCamera camera;
} WSModShadowReuse;

/// Call once a frame, before the map would be drawn; do as it says, since it remembers its answer.
///
/// @param reuse   What it remembers.
/// @param camera  This frame's camera.
/// @param now_ms  The time now, in milliseconds.
/// @param kept    Whether the last map is still there to use.
/// @param wish    Whether a frame that uses it again is wished for.
/// @return What to do.
[[nodiscard]] WSModShadowReuseAnswer wsmod_reuse_rule_step(WSModShadowReuse* reuse,
                                                             const WSModShadowReuseCamera* camera, double now_ms,
                                                             bool kept, WSModShadowReuseWish wish);

#endif
