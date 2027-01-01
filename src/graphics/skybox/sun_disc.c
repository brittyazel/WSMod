// sun_disc.c - see sun_disc.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sun_disc.h"

#include "../../platform/game/model_layout.h"
#include "../../platform/game/sky_things.h"
#include "../../platform/memory.h"

#include <math.h>
#include <string.h>

// a model: its bones' matrices to the camera's space, as it was last posed (FUN_1402fb310)
static constexpr uint64_t MODEL_BONES = 0x338;
// its data: what the game's numbers for places on a model stand for
static constexpr uint64_t DATA_PLACE_COUNT = 0x260;
static constexpr uint64_t DATA_PLACES = 0x268;
static constexpr uint64_t DATA_NUMBER_COUNT = 0x270;
static constexpr uint64_t DATA_NUMBERS = 0x278;
static constexpr uint32_t DISC_NUMBER = 9;

/// Makes three numbers a unit vector.
///
/// @param way  They; changed.
/// @return False if they are far from being one.
static bool make_unit(float way[3]) {
    const float squared = way[0] * way[0] + way[1] * way[1] + way[2] * way[2];
    if (!(squared > 0.25f) || !(squared < 4.0f)) {
        return false;
    }
    for (int axis = 0; axis < 3; axis++) {
        way[axis] /= sqrtf(squared);
    }
    return true;
}

/// By its bone: every step is read through wsmod_memory_read, as a sky may be half loaded. Against the model's first
/// bone, which is the model itself: no sun's is animated. Both bones are of one pose, however old that is. Until
/// 2027-01-01 it was against the model's matrix and the camera of this frame, and the game does not pose a sun anew in
/// each: one that was not went around by as much as it was off, in every frame, and flashed wherever it came by.
bool wsmod_sun_disc(const uint64_t model, float own[3]) {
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
    float first[4][4];
    float disc[4][4];
    const uint64_t bones = wsmod_memory_pointer(model + MODEL_BONES);
    if (!wsmod_memory_read(bones, first, sizeof first) ||
        !wsmod_memory_read(bones + bone * sizeof disc, disc, sizeof disc) || !make_unit(disc[2])) {
        return false;
    }
    for (int axis = 0; axis < 3; axis++) {
        if (!make_unit(first[axis])) {
            return false;
        }
        // the disc is ahead: down the bone's third axis
        own[axis] = -(disc[2][0] * first[axis][0] + disc[2][1] * first[axis][1] + disc[2][2] * first[axis][2]);
    }
    return make_unit(own);
}

/// A sun's disc moves about on its model.
void wsmod_sun_discs_measure() {
    WSModSkyThing* sun;
    for (size_t i = 0; (sun = wsmod_sky_thing_at(i)) != nullptr; i++) {
        float own[3];
        if (sun->kind == WSMOD_SKY_THING_SUN && wsmod_sun_disc(sun->model, own)) {
            memcpy(sun->own, own, sizeof own);
            sun->measured = true;
        }
    }
}
