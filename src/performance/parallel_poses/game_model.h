// game_model - what parallel_poses reads and calls on the game's model instances (class C_140b63970, build 16042)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_POSES_GAME_MODEL_H
#define WSMOD_PARALLEL_POSES_GAME_MODEL_H

#include <stdint.h>

/// FUN_140300dd0: brings a model's pose up to date for `flags` (the bone lookup passes 8). Returns at once when the
/// pose's stamp (+0x574) matches its scene's frame (scene +0xdc) and the flags were met.
///
/// @param model  The model.
/// @param flags  What the pose must have.
/// @return 0, or a negative error the callers ignore.
typedef uint64_t PoseUpdate(uint8_t* model, uint32_t flags);

/// The flags the bone lookup asks a pose for.
static constexpr uint32_t WSMOD_POSE_LOOKUP_FLAGS = 8;

/// Call to take a reference on a model (its slot 0, an atomic increment), so it outlives the game's use of it.
///
/// @param model  The model.
void wsmod_game_model_add_ref(uint8_t* model);

/// Call to give a reference back (its slot 1), which frees the model when it was the last.
///
/// @param model  The model.
void wsmod_game_model_release(uint8_t* model);

/// Call to get a model's scene (+0x10), whose frame counter tells the frame.
///
/// @param model  The model.
/// @return The scene, or nullptr while it has none (not placed yet, or being taken down).
[[nodiscard]] const uint8_t* wsmod_game_model_scene(const uint8_t* model);

/// Call to get a scene's frame counter (+0xdc), which a current pose's stamp matches.
///
/// @param scene  The scene.
/// @return The frame.
[[nodiscard]] uint32_t wsmod_game_scene_frame(const uint8_t* scene);

/// Call to read a model's scene and that scene's frame where either may be gone (each read is checked, so nothing
/// faults).
///
/// @param model  The model, or nullptr.
/// @param scene  Receives the scene.
/// @param frame  Receives its frame.
/// @return False if the model is nullptr, has no scene, or a read failed.
[[nodiscard]] bool wsmod_game_model_frame_checked(const uint8_t* model, const uint8_t** scene, uint32_t* frame);

/// Call to ask whether the bone lookup would evaluate the model's pose now: the game's own test, the model's +0x578
/// (set to the pose's stamp when the pose is evaluated for the lookup's flags) behind its scene's +0xe0. A lookup
/// that finds it false reads the bones as they are.
///
/// @param model  The model.
/// @return Whether a lookup would evaluate it; false while it has no scene (being taken down: nothing to evaluate).
[[nodiscard]] bool wsmod_game_model_lookup_would_evaluate(const uint8_t* model);

/// Call to get the frame a model's pose was last evaluated for (+0x574).
///
/// @param model  The model.
/// @return The stamp.
[[nodiscard]] uint32_t wsmod_game_model_stamp(const uint8_t* model);

/// Call to set that stamp (check mode puts it back by one so the game evaluates the pose again).
///
/// @param model  The model.
/// @param stamp  The stamp.
void wsmod_game_model_set_stamp(uint8_t* model, uint32_t stamp);

/// Call to ask whether a model's pose comes from a parent model (+0x4c0, which the pose update evaluates first for
/// the lookup's flags). Evaluating such a model would evaluate the parent too, which may be shared: those are left to
/// the game. (+0x4c8 is only read for flags 0x602, never the lookup's, and is set on most models: not a reason.)
///
/// @param model  The model.
/// @return Whether it has one.
[[nodiscard]] bool wsmod_game_model_borrows_pose(const uint8_t* model);

#endif
