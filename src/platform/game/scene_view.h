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
//     some off the list (game/character_list).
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

/// The scene's six frustum planes (normals outwards, distance), for the view it is set to. As the view is set they are
/// the whole view's; while its lists are built from inside a room they are narrowed to the doorway or window that the
/// outdoors is seen through, and stay so until the next view is set: what stands in the room is outside them.
constexpr size_t WSMOD_SCENE_PLANES = 0x690;
/// The whole view's again, kept as the building of its lists begins: before that they are the last view's.
constexpr size_t WSMOD_SCENE_WHOLE_PLANES = 0x6f0;
/// Where the scene's camera is (three floats): the last frame's until the next frame is rendered.
constexpr size_t WSMOD_SCENE_EYE = 0x390;
/// How far that is under water, in metres (a float): below 0 over it.
constexpr size_t WSMOD_SCENE_UNDER_WATER = 0x10a4;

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

/// Runs on the main thread once a frame, when the world's shadow map is about to be rendered or would be.
///
/// @param rendered  False when the map rendered last is used again instead: nothing is listed for it in this frame.
typedef void WSModShadowRenderStarts(bool rendered);

/// Decides, on the main thread once a frame, whether the world's shadow map rendered last is used again instead of
/// rendering it.
///
/// @param kept        Whether it can be: the last render worked, was this scene's and into the same map. If not, the
///                    map is rendered whatever this returns.
/// @param inverse     The camera's inverse view matrix (rows: its axes in the world, then where it is).
/// @param projection  Its projection matrix.
/// @return True to use it again.
typedef bool WSModShadowReuseDecision(bool kept, const float* inverse, const float* projection);

/// What a feature has rendered in a frame that uses the last shadow map again: what is around a point, its
/// characters and scenery (that in the shade too, which the game gives no shadow). Both run on the main thread. In
/// between, the game binds its shadow map, clears it and runs the map's pass as ever: the feature keeps the map from
/// being changed.
typedef struct {
    /// Runs before it.
    ///
    /// @param scene    The world's scene.
    /// @param at       Receives the point, in the world.
    /// @param reach_m  Receives how far from the line along the light through the point the view reaches, in metres.
    /// @return False to render nothing in this frame.
    bool (*begins)(const uint8_t* scene, float at[3], float* reach_m);

    /// Runs after it, if `begins` returned true.
    void (*ends)();
} WSModShadowCharactersRender;

/// Runs each time the characters in a scene's view have been listed, for any scene and view, on the job's thread; what
/// queues and draws them waits for it.
///
/// @param scene  The scene.
typedef void WSModCharactersListed(uint8_t* scene);

/// How many of each can be registered.
constexpr size_t WSMOD_MAX_SCENE_VIEW_HANDLERS = 4;

/// Call to check, before hooking anything, that the four functions are the build this was written for.
///
/// @return True if their first bytes are what this build has.
[[nodiscard]] bool wsmod_scene_view_known();

/// Call to get the world's scene.
///
/// @return The scene, or nullptr before there is a world.
[[nodiscard]] const uint8_t* wsmod_scene_view_world();

/// Call to learn whether a light is the outdoors' of the world: its sun and sky. (Its shadow map does not tell: with
/// shadows turned off in the game's options it has none.) Only on the thread that renders.
///
/// @param light  The light's block, by its address in the game.
/// @return True if it is; false for a room's, and for a character's in a window.
[[nodiscard]] bool wsmod_scene_view_is_outdoor_light(const void* light);

/// Call to get the player's character: what draws its unit in the world (game/character_list has its layout).
///
/// @return It, or nullptr before there is one.
[[nodiscard]] const uint8_t* wsmod_scene_view_player();

/// Call from a feature's apply to have a say over the box test. The first call installs the hook. The handler is
/// copied; handlers run in the order they were registered.
///
/// @param handler  The function to run.
/// @return False if the game's code is not known, the hook cannot be installed or there are too many handlers. The
///         reason is in the log; the game is untouched.
[[nodiscard]] bool wsmod_scene_view_handle_boxes(const WSModBoxHandler* handler);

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
[[nodiscard]] bool wsmod_scene_view_render_characters(const WSModShadowCharactersRender* render);

/// Call, on the thread that renders, when what the shadow map holds may be gone (the game replaced its device): the
/// next frame renders it.
void wsmod_scene_view_forget_shadow_map();

/// Call from a feature's apply to be told when a view's characters have been listed. The first call installs the hook.
///
/// @param listed  The function to run.
/// @return False as wsmod_scene_view_handle_boxes.
[[nodiscard]] bool wsmod_scene_view_watch_characters(WSModCharactersListed* listed);

/// Call, on the thread that renders, whenever it changes, to say how far from the camera the world's shadows have faded
/// out: what casts only past it can then be left out of the shadow map. For the feature that sets that distance.
///
/// @param metres  The distance, or 0 when it is not known (the start): nothing is left out for being far.
void wsmod_scene_view_set_shadow_distance(float metres);

/// Call, on the thread that renders, whenever it changes, to say how far from the camera shadows show in the air, as
/// gaps between beams of light: what casts one there stays in the shadow map, though no shadow on the ground needs it.
///
/// @param metres  The distance, or 0 when they do not show (the start).
void wsmod_scene_view_set_air_distance(float metres);

/// Call, on the thread that renders, to have the world's shadows cast another way from the next map drawn on. The game
/// has one direction for every zone and hour. wsmod_scene_view_watch_shadows must have been called.
///
/// @param to_sun  The direction to the sun, a unit vector pointing well up; nullptr for the game's own.
void wsmod_scene_view_set_to_sun(const float* to_sun);

/// Call, on the thread that renders, to say how much of its light the sun or moon gives: less while one hands over to
/// the other. What draws that light asks wsmod_scene_view_sunlight.
///
/// @param share  0 to 1.
void wsmod_scene_view_set_sunlight(float share);

/// Call, on the thread that renders, to learn it.
///
/// @return 0 to 1; 1 unless wsmod_scene_view_set_sunlight said otherwise.
[[nodiscard]] float wsmod_scene_view_sunlight();

/// Call, on any thread working for a scene's view, to learn whether that view is the world's shadow map.
///
/// @param scene  The scene.
/// @return What it is drawn for (valid while the thread works for the view), or nullptr if it is not.
[[nodiscard]] const WSModShadowCamera* wsmod_scene_view_shadow_camera(const uint8_t* scene);

#endif
