// ring_shape.c - see ring_shape.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "ring_shape.h"

#include "../../platform/game/model_layout.h"
#include "../../platform/game/model_points.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"

#include <math.h>
#include <string.h>

const float WSMOD_INNER_RING_AXIS[3] = {-0.0740f, 0.9973f, 0.0039f};

static constexpr size_t POINT_BYTES = 24;
static constexpr size_t POINT_SOLID = 15;
static constexpr size_t POINT_ACROSS = 22;
/// How far from the viewer the points are.
static constexpr float RADIUS = 1900.0f;
static constexpr uint32_t RING_POINTS = 291;

/// Reads a 16-bit float that is not negative.
///
/// @param at  Where it is.
/// @return It.
static float half_at(const uint8_t* at) {
    uint16_t bits;
    memcpy(&bits, at, sizeof bits);
    const int exponent = (bits >> 10) & 31;
    const float part = (float)(bits & 1023) / 1024.0f;
    return exponent == 0 ? ldexpf(part, -14) : ldexpf(1.0f + part, exponent - 15);
}

/// Changes the points: keeps how far around each is, and puts it as far from the middle of the band as the picture's
/// place says.
///
/// @param points  They: 24 bytes each, the place first (three 16-bit numbers), how solid it is at 15, and the place in
///                the picture at 20 (two 16-bit floats; the second goes from 0.5 to 1 across the band).
/// @param count   How many.
static void shape_ring(uint8_t* points, const size_t count) {
    const float* axis = WSMOD_INNER_RING_AXIS;
    const float most = tanf(WSMOD_INNER_RING_DEGREES / 2.0f * 3.14159265f / 180.0f) * RADIUS;
    for (size_t i = 0; i < count; i++) {
        uint8_t* point = points + i * POINT_BYTES;
        int16_t place[3];
        memcpy(place, point, sizeof place);
        const float off = (float)place[0] * axis[0] + (float)place[1] * axis[1] + (float)place[2] * axis[2];
        float level[3];
        float squared = 0.0f;
        for (int k = 0; k < 3; k++) {
            level[k] = (float)place[k] - off * axis[k];
            squared += level[k] * level[k];
        }
        if (!(squared > 1.0f)) {
            continue;
        }
        const float across = fmaxf(fminf((half_at(point + POINT_ACROSS) - 0.75f) * 4.0f, 1.0f), -1.0f);
        for (int k = 0; k < 3; k++) {
            place[k] = (int16_t)lroundf(level[k] / sqrtf(squared) * RADIUS + across * most * axis[k]);
        }
        memcpy(point, place, sizeof place);
        point[POINT_SOLID] = 255;
    }
}

/// The model's data has a list of such movements, each with its keys: one that has two is given the first one's value
/// for both.
bool wsmod_ring_stop_picture(const uint64_t model) {
    static constexpr uint64_t DATA_MOVEMENTS = 0x1e0; // how many, then where
    static constexpr uint64_t MOVEMENT_KEYS = 0x58; // how many, then where their times are, and their values
    uint64_t data = 0;
    uint64_t movements[2] = {};
    uint64_t keys[3] = {};
    float values[2][2];
    if (!wsmod_memory_read(model + WSMOD_MODEL_DATA, &data, sizeof data) ||
        !wsmod_memory_read(data + DATA_MOVEMENTS, movements, sizeof movements)) {
        return false;
    }
    if (movements[0] != 1 || !wsmod_memory_read(movements[1] + MOVEMENT_KEYS, keys, sizeof keys)) {
        return true; // not what is known
    }
    if (keys[0] != 2 || !wsmod_memory_read(keys[2], values, sizeof values)) {
        return true;
    }
    const bool starts_at_0 = values[0][0] == 0.0f && values[0][1] == 0.0f;
    const bool goes_around = values[1][0] == 0.0f && fabsf(values[1][1]) == 1.0f;
    if (!starts_at_0 || !goes_around) {
        return true; // done, or not what is known
    }
    memset((uint8_t*)(uintptr_t)keys[2] + sizeof values[0], 0, sizeof values[1]);
    return true;
}

/// Makes the ring whole as it is loaded, if it is the one this knows.
///
/// @param points  Its points.
static void change_ring(const WSModModelPoints* points) {
    if (points->count == RING_POINTS && points->size == POINT_BYTES) {
        shape_ring(points->bytes, points->count);
        wsmod_log("skybox: the inner ring made whole");
    }
    else {
        wsmod_log("skybox: the inner ring is not the model this knows, it stays as it is");
    }
}

/// By its file's name.
bool wsmod_ring_shape_install() {
    return wsmod_model_points_change("algoroc_ring_001", change_ring);
}
