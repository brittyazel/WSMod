// game_model.c - the game's model instances (see game_model.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "game_model.h"

#include "../../platform/memory.h"

#include <stddef.h>
#include <string.h>

static constexpr size_t MODEL_SCENE = 0x10;
static constexpr size_t SCENE_FRAME = 0xdc;
static constexpr size_t MODEL_STAMP = 0x574;
static constexpr size_t MODEL_LOOKUP_STAMP = 0x578;
static constexpr size_t SCENE_LOOKUP_FRAME = 0xe0;
static constexpr size_t MODEL_PARENT_POSE = 0x4c0;
static constexpr size_t ADD_REF_SLOT = 0;
static constexpr size_t RELEASE_SLOT = 1;

/// A model's AddRef (slot 0, FUN_140001e50) or Release (slot 1, FUN_1402f39a0).
///
/// @param object  The model.
/// @return The count after.
typedef uint32_t CountMethod(void* object);

/// Calls one of the model's two counting methods through its vtable; the count it returns is not needed.
///
/// @param model  The model.
/// @param slot   ADD_REF_SLOT or RELEASE_SLOT.
static void call_count_method(uint8_t* model, const size_t slot) {
    CountMethod* const* methods;
    memcpy(&methods, model, sizeof methods);
    CountMethod* method = methods[slot];
    (void)method(model);
}

/// Reads a pointer stored at any alignment.
///
/// @param at  Where it is stored.
/// @return The pointer.
static const uint8_t* read_pointer(const uint8_t* at) {
    const uint8_t* pointer;
    memcpy(&pointer, at, sizeof pointer);
    return pointer;
}

/// Calls the vtable slot 0 method.
void wsmod_game_model_add_ref(uint8_t* model) {
    call_count_method(model, ADD_REF_SLOT);
}

/// Calls the vtable slot 1 method.
void wsmod_game_model_release(uint8_t* model) {
    call_count_method(model, RELEASE_SLOT);
}

/// Reads the pointer at +0x10.
const uint8_t* wsmod_game_model_scene(const uint8_t* model) {
    return read_pointer(model + MODEL_SCENE);
}

/// Reads the counter at +0xdc.
uint32_t wsmod_game_scene_frame(const uint8_t* scene) {
    uint32_t frame;
    memcpy(&frame, scene + SCENE_FRAME, sizeof frame);
    return frame;
}

/// Reads the stamp at +0x574.
uint32_t wsmod_game_model_stamp(const uint8_t* model) {
    uint32_t stamp;
    memcpy(&stamp, model + MODEL_STAMP, sizeof stamp);
    return stamp;
}

/// Writes the stamp at +0x574.
void wsmod_game_model_set_stamp(uint8_t* model, const uint32_t stamp) {
    memcpy(model + MODEL_STAMP, &stamp, sizeof stamp);
}

/// Subtracts the scene's +0xe0 from the model's +0x578 and tests the sign, as the lookup does.
bool wsmod_game_model_lookup_would_evaluate(const uint8_t* model) {
    const uint8_t* scene = wsmod_game_model_scene(model);
    if (!scene) {
        return false;
    }
    int32_t model_stamp;
    int32_t scene_frame;
    memcpy(&model_stamp, model + MODEL_LOOKUP_STAMP, sizeof model_stamp);
    memcpy(&scene_frame, scene + SCENE_LOOKUP_FRAME, sizeof scene_frame);
    // as FUN_1402fb0f0 does: the difference, signed, so the counters may wrap
    const int32_t behind = (int32_t)((uint32_t)model_stamp - (uint32_t)scene_frame);
    return behind < 0;
}

/// Tests the pointer at +0x4c0 for nullptr.
bool wsmod_game_model_borrows_pose(const uint8_t* model) {
    return read_pointer(model + MODEL_PARENT_POSE) != nullptr;
}

/// Reads +0x10 of the model, then +0xdc of the scene, each with wsmod_memory_read.
bool wsmod_game_model_frame_checked(const uint8_t* model, const uint8_t** scene, uint32_t* frame) {
    if (!model) {
        return false;
    }
    const uint64_t scene_field = (uint64_t)(uintptr_t)model + MODEL_SCENE;
    if (!wsmod_memory_read(scene_field, scene, sizeof *scene) || !*scene) {
        return false;
    }
    const uint64_t frame_field = (uint64_t)(uintptr_t)*scene + SCENE_FRAME;
    return wsmod_memory_read(frame_field, frame, sizeof *frame);
}
