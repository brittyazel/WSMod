// scene_view - what the world's scene is being drawn for, shared by the features that leave things out of a view
//
// The game draws the world's scene twice a frame: into the sun's shadow map, then for the camera (build 16042). For
// each it lists what is in that view, asking FUN_14035bdf0 whether a box is in it. This module owns the hooks more
// than one feature needs for that, so none hooks a function twice:
//   - FUN_14035bdf0, the box test (job threads and the main thread): registered handlers may answer "not in view" for
//     a box the game keeps, which gives it exactly the state of one outside the view;
//   - FUN_14036f190, the shadow map's render (main thread): the camera is already set as it starts, so while it runs
//     the camera and the direction of the sunlight are known, and what casts no shadow that shows can be left out
//     (utils/shadow_reach). One feature may have it left out in a frame: the map drawn last is then used again, since
//     the game keeps where it lies in the world and works the rest out from each frame's camera;
//   - FUN_14036ec90, which sets the scene to a view: in a frame that uses the last map again, one feature may have
//     what is around a point (characters and scenery) rendered alone, for maps of its own: the light's view is
//     narrowed to them there, and the scene's ground and effects are left out;
//   - FUN_14035b0e0, the job that lists the characters in a view, for either: told once it is done, a feature may take
//     some off the list (game/character_list);
//   - FUN_1403640d0, in the job that lists the scenery in a view, for either: one feature may add to it before.
// What is in view and what casts a shadow into view are different questions: an object left out of one list says
// nothing about the other. Each hook is installed only if the function starts with the bytes this build has.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_SCENE_VIEW_H
#define WSMOD_GAME_SCENE_VIEW_H

#include "../../utils/shadow_reach.h"

#include <stddef.h>
#include <stdint.h>

/// One feature's say over the box test.
typedef struct {
    /// Runs for each box tested, for any scene and view, on the thread that tests it (it may be any).
    ///
    /// @param context     The `context` field below.
    /// @param scene       The scene.
    /// @param bounds      The box: smallest corner (three floats at 0), largest (at 4).
    /// @param returns_to  Where the game's call returns to, to tell what is being tested.
    /// @param in_view     The game's answer.
    /// @return True to answer "not in view" (the later handlers are then skipped).
    bool (*leave_out)(void* context, const uint8_t* scene, const float* bounds, uintptr_t returns_to, bool in_view);

    void* context; ///< Passed to `leave_out`.
} WSModBoxHandler;

/// Tells whether a box in a scene's view is hidden behind something, on any thread, while that view is drawn.
///
/// @param scene  The scene.
/// @param min    The box's smallest corner, in the world.
/// @param max    Its largest corner.
/// @return True only if nothing of it can show; false when that is not known.
typedef bool WSModBoxHidden(const uint8_t* scene, const float min[3], const float max[3]);

/// Runs on the main thread once a frame, when the world's shadow map is about to be rendered or would be.
///
/// @param rendered  False when the map rendered last is used again instead: nothing is listed for it in this frame.
typedef void WSModShadowRenderStarts(bool rendered);

/// Decides, on the main thread once a frame, whether the world's shadow map rendered last is used again instead of
/// rendering it.
///
/// @param kept        Whether it can be: the last render worked, was this scene's, and into the same map. If not, the
///                    map is rendered whatever this returns.
/// @param inverse     The camera's inverse view matrix (rows: its axes in the world, then where it is).
/// @param projection  Its projection matrix.
/// @return True to use it again.
typedef bool WSModShadowReuseDecision(bool kept, const float* inverse, const float* projection);

/// What a feature has rendered in a frame that uses the last shadow map again: what is around a point, its
/// characters and scenery (that in the shade too, which the game gives no shadow). Both run on the main thread. In
/// between, the game binds its shadow map, clears it, and runs the map's pass as ever: the feature keeps the map from
/// being changed.
typedef struct {
    /// Runs before it.
    ///
    /// @param scene    The world's scene.
    /// @param at       Receives the point, in the world.
    /// @param reach_m  Receives how far from the line along the light through the point the view reaches, in meters.
    /// @return False to render nothing in this frame.
    bool (*begins)(const uint8_t* scene, float at[3], float* reach_m);

    /// Runs after it, if `begins` returned true.
    void (*ends)();
} WSModShadowAroundRender;

/// Runs each time the characters in a scene's view have been listed, for any scene and view, on the job's thread; what
/// queues and draws them waits for it.
///
/// @param scene  The scene.
typedef void WSModCharactersListed(uint8_t* scene);

/// Runs each time the scenery in a scene's view is about to be listed, for any scene and view, on the job's thread.
///
/// @param scene  The scene.
typedef void WSModPropsListing(uint8_t* scene);

/// How many of each can be registered.
constexpr size_t WSMOD_MAX_SCENE_VIEW_HANDLERS = 8;

/// Call to check, before hooking anything, that the four functions are the build this was written for.
///
/// @return True if their first bytes are what this build has.
[[nodiscard]] bool wsmod_scene_view_known();

/// Call from a feature's apply to have a say over the box test. The first call installs the hook. The handler is
/// copied; handlers run in the order they were registered.
///
/// @param handler  The function to run.
/// @return False if the game's code is not known, the hook cannot be installed, or there are too many handlers. The
///         reason is in the log; the game is untouched.
[[nodiscard]] bool wsmod_scene_view_handle_boxes(const WSModBoxHandler* handler);

/// Call from a feature's apply to tell the box test of the scenery (FUN_1403640d0's: buildings' props, trees, all that
/// stands about) from the others: for WSModBoxHandler's `returns_to`.
///
/// @return Where the game's call returns to; 0 if its code is not known.
[[nodiscard]] uintptr_t wsmod_scene_view_props_test();

/// Call from a feature's apply to answer wsmod_scene_view_box_hidden for all. One feature can.
///
/// @param hidden  The function to ask.
void wsmod_scene_view_set_box_hidden(WSModBoxHidden* hidden);

/// Call, while a scene's view is drawn, before drawing something of one's own that the game does not test.
///
/// @param scene  The scene.
/// @param min    A box around it: the smallest corner, in the world.
/// @param max    The largest corner.
/// @return True if it is hidden behind something; false also when no feature can tell.
[[nodiscard]] bool wsmod_scene_view_box_hidden(const uint8_t* scene, const float min[3], const float max[3]);

/// Call from a feature's apply to be told, once a frame, when the world's shadow map is about to be rendered (or is
/// used again), and to make wsmod_scene_view_shadow_camera work. The first call installs the hook.
///
/// @param starts  The function to run.
/// @return False as wsmod_scene_view_handle_boxes.
[[nodiscard]] bool wsmod_scene_view_watch_shadows(WSModShadowRenderStarts* starts);

/// Call from a feature's apply to decide in which frames the world's shadow map is rendered. The first call installs
/// the hook. One feature can.
///
/// @param decision  The function to ask.
/// @return False as wsmod_scene_view_handle_boxes, or if another feature decides already: the map is rendered every
///         frame.
[[nodiscard]] bool wsmod_scene_view_reuse_shadows(WSModShadowReuseDecision* decision);

/// Call from a feature's apply to have the characters and scenery around a point rendered in the frames that use
/// the last shadow map again. The first call installs the hooks. One feature can. While it renders,
/// wsmod_scene_view_shadow_camera returns nullptr, and those told by wsmod_scene_view_watch_shadows were told the map
/// is not rendered.
///
/// @param render  What to run around it; copied.
/// @return False as wsmod_scene_view_handle_boxes, or if another feature does already.
[[nodiscard]] bool wsmod_scene_view_render_around(const WSModShadowAroundRender* render);

/// Call, on the thread that renders, when what the shadow map holds may be gone and the feature that decides on its
/// reuse has ended (the game replaced its device): from then on every frame renders it, and nothing is rendered alone.
void wsmod_scene_view_stop_reusing_shadows();

/// Call from a feature's apply to be told when a view's characters have been listed. The first call installs the hook.
///
/// @param listed  The function to run.
/// @return False as wsmod_scene_view_handle_boxes.
[[nodiscard]] bool wsmod_scene_view_watch_characters(WSModCharactersListed* listed);

/// Call from a feature's apply to be told when a view's scenery is about to be listed. The first call installs the
/// hook. One feature can.
///
/// @param listing  The function to run.
/// @return False as wsmod_scene_view_handle_boxes, or if another feature is told already.
[[nodiscard]] bool wsmod_scene_view_watch_props(WSModPropsListing* listing);

/// Call, on the thread that renders, whenever it changes, to say how far from the camera the world's shadows have faded
/// out: what casts only past it can then be left out of the shadow map. For the feature that sets that distance.
///
/// @param meters  The distance, or 0 when it is not known (the start): nothing is left out for being far.
void wsmod_scene_view_set_shadow_distance(float meters);

/// Call, on the thread that renders, whenever it changes, to say how far from the camera shadows show in the air, as
/// gaps between beams of light: what casts one there stays in the shadow map, though no shadow on the ground needs it.
///
/// @param meters  The distance, or 0 when they do not show (the start).
/// @param above   From what height of the world up they show.
void wsmod_scene_view_set_air_distance(float meters, float above);

/// Call, on the thread that renders, to learn it.
///
/// @return The distance, 0 while shadows do not show in the air.
[[nodiscard]] float wsmod_scene_view_air_distance();

/// Call, on the thread that renders, to have the world's shadows cast another way from the next map drawn on. The game
/// has one direction for every zone and hour. For game/sky_light. wsmod_scene_view_watch_shadows must have been called.
///
/// @param to_sun  The direction to the sun, a unit vector pointing well up; nullptr for the game's own.
void wsmod_scene_view_set_to_sun(const float* to_sun);

/// Call, on any thread working for a scene's view, to learn whether that view is the world's shadow map.
///
/// @param scene  The scene.
/// @return What it is drawn for (valid while the thread works for the view), or nullptr if it is not.
[[nodiscard]] const WSModShadowCamera* wsmod_scene_view_shadow_camera(const uint8_t* scene);

/// Call, on any thread working for a scene's view, to learn whether that view is what the player's camera sees of the
/// world. The scene's matrix to clip space is the camera's then.
///
/// @param scene  The scene.
/// @return True if it is.
[[nodiscard]] bool wsmod_scene_view_is_camera(const uint8_t* scene);

#endif
