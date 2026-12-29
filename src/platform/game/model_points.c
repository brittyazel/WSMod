// model_points.c - the hook on FUN_14030dbb0 (see model_points.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "model_points.h"

#include "image.h"
#include "model_layout.h"
#include "sky_models.h"
#include "../hook.h"
#include "../log.h"
#include "../memory.h"

#include <stddef.h>
#include <string.h>

/// FUN_14030dbb0: makes what is drawn of a model from its file, once that is read and its pointers are set.
///
/// @param resource  The model's resource.
typedef void BuildModel(uint8_t* resource);
static constexpr uint32_t BUILD_MODEL_RVA = 0x30dbb0;
#define BUILD_MODEL_START "4C 8B DC 53 48 83 EC 40 48 8B 41 38 49 89 6B 08 49 89 73 10 49 89 7B 18"
static BuildModel build_model_detour;
static BuildModel* g_real_build_model;

/// Where the resource has its data.
static constexpr uint64_t RESOURCE_DATA = 0x38;
/// Where the data's geometry has its points.
static constexpr uint64_t GEOMETRY_POINTS = 0x40;

static constexpr size_t MOST_CHANGES = 4;

static struct {
    const char* name;
    WSModModelPointsChange* change;
} g_changes[MOST_CHANGES]; ///< Fixed once the features have been applied.
static size_t g_change_count;

/// Finds a resource's points.
///
/// @param resource  The resource.
/// @return They; none if any of it cannot be read.
static WSModModelPoints points_of(const uint64_t resource) {
    uint64_t data = 0;
    uint64_t geometry = 0;
    uint64_t points = 0;
    struct {
        uint32_t count;
        uint16_t bytes;
        uint16_t parts;
    } shape = {};
    if (!wsmod_memory_read(resource + RESOURCE_DATA, &data, sizeof data) ||
        !wsmod_memory_read(data + WSMOD_MODEL_DATA_GEOMETRY, &geometry, sizeof geometry) ||
        !wsmod_memory_read(geometry + WSMOD_MODEL_POINT_COUNT, &shape, sizeof shape) ||
        !wsmod_memory_read(geometry + GEOMETRY_POINTS, &points, sizeof points) ||
        !wsmod_memory_readable((const void*)(uintptr_t)points, shape.count * (size_t)shape.bytes)) {
        const WSModModelPoints none = {};
        return none;
    }
    const WSModModelPoints found = {
            .bytes = (uint8_t*)(uintptr_t)points,
            .count = shape.count,
            .size = shape.bytes,
        };
    return found;
}

/// Replacement for FUN_14030dbb0 (see BuildModel): the points of the files asked for are changed first.
///
/// @param resource  Passed on.
static void build_model_detour(uint8_t* resource) {
    const uint64_t at = (uint64_t)(uintptr_t)resource;
    char name[WSMOD_MODEL_NAME_SIZE];
    if (wsmod_model_file_name(at, name)) {
        for (size_t i = 0; i < g_change_count; i++) {
            if (strstr(name, g_changes[i].name)) {
                const WSModModelPoints points = points_of(at);
                g_changes[i].change(&points);
            }
        }
    }
    g_real_build_model(resource);
}

/// Hooks it the first time.
bool wsmod_model_points_change(const char* name, WSModModelPointsChange* change) {
    if (g_change_count == MOST_CHANGES) {
        wsmod_log("model_points: too many changes");
        return false;
    }
    if (!g_real_build_model) {
        if (!wsmod_game_image_matches_pattern(BUILD_MODEL_RVA, BUILD_MODEL_START)) {
            wsmod_log("model_points: the code that builds models is not the build this knows");
            return false;
        }
        if (!wsmod_hook_install(BUILD_MODEL_RVA, (void*)build_model_detour, (void**)&g_real_build_model)) {
            wsmod_log("model_points: hook failed");
            return false;
        }
    }
    g_changes[g_change_count].name = name;
    g_changes[g_change_count].change = change;
    g_change_count++;
    return true;
}
