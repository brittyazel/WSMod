// sun_disc.c - see sun_disc.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sun_disc.h"

#include "../../platform/memory.h"

#include <math.h>

/// The camera's axes in the world, in the scene: rows of four floats.
static constexpr uint64_t SCENE_CAMERA = 0x4c0;
// a model: its data, and its bones' matrices to the camera's space (FUN_1402fb310)
static constexpr uint64_t MODEL_DATA = 0x40;
static constexpr uint64_t MODEL_BONES = 0x338;
// its data: what the game's numbers for places on a model stand for
static constexpr uint64_t DATA_PLACE_COUNT = 0x260;
static constexpr uint64_t DATA_PLACES = 0x268;
static constexpr uint64_t DATA_NUMBER_COUNT = 0x270;
static constexpr uint64_t DATA_NUMBERS = 0x278;
static constexpr uint32_t DISC_NUMBER = 9;

/// Reads a pointer.
///
/// @param at  Where it is.
/// @return It, or 0 if it cannot be read.
static uint64_t pointer_at(const uint64_t at) {
    uint64_t pointer = 0;
    return wsmod_memory_read(at, &pointer, sizeof pointer) ? pointer : 0;
}

/// By its bone: every step is read through wsmod_memory_read, as a sky may be half loaded.
bool wsmod_sun_disc(const uint8_t* scene, const uint64_t model, float to_disc[3]) {
    const uint64_t data = pointer_at(model + MODEL_DATA);
    uint32_t number_count = 0;
    uint32_t place_count = 0;
    uint16_t place = 0;
    uint16_t bone = 0;
    if (!data || !wsmod_memory_read(data + DATA_NUMBER_COUNT, &number_count, sizeof number_count) ||
        !wsmod_memory_read(data + DATA_PLACE_COUNT, &place_count, sizeof place_count) ||
        number_count <= DISC_NUMBER ||
        !wsmod_memory_read(pointer_at(data + DATA_NUMBERS) + DISC_NUMBER * sizeof place, &place, sizeof place) ||
        place >= place_count ||
        !wsmod_memory_read(pointer_at(data + DATA_PLACES) + place * 4u + sizeof bone, &bone, sizeof bone)) {
        return false;
    }
    float matrix[4][4];
    float camera[4][4];
    if (!wsmod_memory_read(pointer_at(model + MODEL_BONES) + bone * sizeof matrix, matrix, sizeof matrix) ||
        !wsmod_memory_read((uint64_t)(uintptr_t)scene + SCENE_CAMERA, camera, sizeof camera)) {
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
