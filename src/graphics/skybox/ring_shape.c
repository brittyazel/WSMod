// ring_shape.c - see ring_shape.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "ring_shape.h"

#include "../../platform/game/image.h"
#include "../../platform/game/model_layout.h"
#include "../../platform/game/sky_models.h"
#include "../../platform/hook.h"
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

/// FUN_14030dbb0: makes what is drawn of a model from its file, once that is read and its pointers are set.
///
/// @param resource  The model's resource.
typedef void BuildModel(uint8_t* resource);
static constexpr uint32_t BUILD_MODEL_RVA = 0x30dbb0;
#define BUILD_MODEL_START "4C 8B DC 53 48 83 EC 40 48 8B 41 38 49 89 6B 08 49 89 73 10 49 89 7B 18"
static BuildModel build_model_detour;
static BuildModel* g_real_build_model;

// the resource: its file's name and its data
static constexpr uint64_t RESOURCE_DATA = 0x38;
// the data's geometry: where its points are
static constexpr uint64_t GEOMETRY_POINTS = 0x40;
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

/// Keeps how far round each point is, and puts it as far from the middle of the band as the picture's place says.
void wsmod_ring_shape(uint8_t* points, const size_t count) {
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
    if (movements[0] != 1 || !wsmod_memory_read(movements[1] + MOVEMENT_KEYS, keys, sizeof keys) || keys[0] != 2 ||
        !wsmod_memory_read(keys[2], values, sizeof values) || values[0][0] != 0.0f || values[0][1] != 0.0f ||
        values[1][0] != 0.0f || fabsf(values[1][1]) != 1.0f) {
        return true; // done, or not what is known
    }
    memset((uint8_t*)(uintptr_t)keys[2] + sizeof values[0], 0, sizeof values[1]);
    return true;
}

/// Whether a resource is the ring.
///
/// @param resource  The resource.
/// @return True if so.
static bool is_ring(const uint64_t resource) {
    char name[WSMOD_MODEL_NAME_SIZE];
    return wsmod_model_file_name(resource, name) && strstr(name, "algoroc_ring_001");
}

/// Replacement for FUN_14030dbb0 (see BuildModel): the ring's points changed first. On whatever thread loads it.
///
/// @param resource  Passed on.
static void build_model_detour(uint8_t* resource) {
    const uint64_t at = (uint64_t)(uintptr_t)resource;
    uint64_t data = 0;
    uint64_t geometry = 0;
    uint64_t points = 0;
    struct {
        uint32_t count;
        uint16_t bytes;
        uint16_t parts;
    } shape = {};
    if (is_ring(at) && wsmod_memory_read(at + RESOURCE_DATA, &data, sizeof data) &&
        wsmod_memory_read(data + WSMOD_MODEL_DATA_GEOMETRY, &geometry, sizeof geometry) &&
        wsmod_memory_read(geometry + WSMOD_MODEL_POINT_COUNT, &shape, sizeof shape) &&
        wsmod_memory_read(geometry + GEOMETRY_POINTS, &points, sizeof points)) {
        const size_t size = shape.count * (size_t)shape.bytes;
        if (shape.count == RING_POINTS && shape.bytes == POINT_BYTES &&
            wsmod_memory_readable((const void*)(uintptr_t)points, size)) {
            wsmod_ring_shape((uint8_t*)(uintptr_t)points, shape.count);
            wsmod_log("skybox: the inner ring made whole");
        }
        else {
            wsmod_log("skybox: the inner ring is not the model this knows, it stays as it is");
        }
    }
    g_real_build_model(resource);
}

/// Checks the bytes, then hooks it.
bool wsmod_ring_shape_install() {
    return wsmod_game_image_matches_pattern(BUILD_MODEL_RVA, BUILD_MODEL_START) &&
        wsmod_hook_install(BUILD_MODEL_RVA, (void*)build_model_detour, (void**)&g_real_build_model);
}
