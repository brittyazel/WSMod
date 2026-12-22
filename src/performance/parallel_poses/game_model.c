// game_model.c - the game's model instances (see game_model.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "game_model.h"

#include <stddef.h>
#include <string.h>

static constexpr size_t MODEL_SCENE = 0x10;
static constexpr size_t MODEL_LOOKUP_STAMP = 0x578;
static constexpr size_t SCENE_LOOKUP_FRAME = 0xe0;

/// Subtracts the scene's +0xe0 from the model's +0x578 and tests the sign, as the lookup does.
bool wsmod_game_model_lookup_would_evaluate(const uint8_t* model) {
    const uint8_t* scene;
    memcpy(&scene, model + MODEL_SCENE, sizeof scene);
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
