// sun_disc.c - see sun_disc.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sun_disc.h"

#include "../../platform/game/model_layout.h"
#include "../../platform/game/sky_things.h"
#include "../../platform/game/world.h"
#include "../../platform/memory.h"

#include <math.h>
#include <string.h>

// a model: its bones' matrices to the camera's space (FUN_1402fb310)
static constexpr uint64_t MODEL_BONES = 0x338;
// its data: what the game's numbers for places on a model stand for
static constexpr uint64_t DATA_PLACE_COUNT = 0x260;
static constexpr uint64_t DATA_PLACES = 0x268;
static constexpr uint64_t DATA_NUMBER_COUNT = 0x270;
static constexpr uint64_t DATA_NUMBERS = 0x278;
static constexpr uint32_t DISC_NUMBER = 9;

/// By its bone: every step is read through wsmod_memory_read, as a sky may be half loaded.
bool wsmod_sun_disc(const uint8_t* scene, const uint64_t model, float to_disc[3]) {
    const uint64_t data = wsmod_memory_pointer(model + WSMOD_MODEL_DATA);
    uint32_t number_count = 0;
    uint32_t place_count = 0;
    uint16_t place = 0;
    uint16_t bone = 0;
    if (!data || !wsmod_memory_read(data + DATA_NUMBER_COUNT, &number_count, sizeof number_count) ||
        !wsmod_memory_read(data + DATA_PLACE_COUNT, &place_count, sizeof place_count) ||
        number_count <= DISC_NUMBER) {
        return false;
    }
    const uint64_t numbers = wsmod_memory_pointer(data + DATA_NUMBERS);
    if (!wsmod_memory_read(numbers + DISC_NUMBER * sizeof place, &place, sizeof place) || place >= place_count) {
        return false;
    }
    const uint64_t places = wsmod_memory_pointer(data + DATA_PLACES);
    if (!wsmod_memory_read(places + place * 4u + sizeof bone, &bone, sizeof bone)) {
        return false;
    }
    float matrix[4][4];
    float camera[4][4];
    if (!wsmod_memory_read(wsmod_memory_pointer(model + MODEL_BONES) + bone * sizeof matrix, matrix, sizeof matrix) ||
        !wsmod_memory_read((uint64_t)(uintptr_t)scene + WSMOD_SCENE_VIEW_AXES, camera, sizeof camera)) {
        return false;
    }
    float squared = 0.0f;
    for (int axis = 0; axis < 3; axis++) {
        // the disc is ahead: down the bone's third axis, in the camera's space
        to_disc[axis] = -(matrix[2][0] * camera[0][axis] + matrix[2][1] * camera[1][axis] +
            matrix[2][2] * camera[2][axis]);
        squared += to_disc[axis] * to_disc[axis];
    }
    if (!(squared > 0.25f) || !(squared < 4.0f)) {
        return false;
    }
    for (int axis = 0; axis < 3; axis++) {
        to_disc[axis] /= sqrtf(squared);
    }
    return true;
}

/// The way to the disc in the world, turned back by the model's axes: a sun's disc moves about on its model.
void wsmod_sun_discs_measure(const uint8_t* scene) {
    WSModSkyThing* sun;
    for (size_t i = 0; (sun = wsmod_sky_thing_at(i)) != nullptr; i++) {
        float axes[3][4];
        float to_disc[3];
        if (sun->kind != WSMOD_SKY_THING_SUN || !wsmod_sun_disc(scene, sun->model, to_disc) ||
            !wsmod_memory_read(sun->model + WSMOD_MODEL_MATRIX, axes, sizeof axes)) {
            continue;
        }
        float own[3];
        for (int axis = 0; axis < 3; axis++) {
            own[axis] = to_disc[0] * axes[axis][0] + to_disc[1] * axes[axis][1] + to_disc[2] * axes[axis][2];
        }
        const float squared = own[0] * own[0] + own[1] * own[1] + own[2] * own[2];
        if (squared > 0.98f && squared < 1.02f) {
            // its axes are unit vectors: it has been placed
            memcpy(sun->own, own, sizeof own);
            sun->measured = true;
        }
    }
}
