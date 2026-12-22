// shadow_casters.c - unlinking unseen characters from the shadow map's list (see shadow_casters.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_casters.h"

#include "../../utils/shadow_reach.h"

#include <string.h>

static constexpr size_t PROP_MODEL = 0x20;
/// The prop's world box: the smallest corner, then (+0x10) the largest.
static constexpr size_t PROP_BOX_MIN = 0x100;
static constexpr size_t PROP_BOX_MAX = 0x110;
static constexpr size_t PROP_LINK = 0x440;
static constexpr size_t PROP_NEXT = 0x448;

/// Reads a pointer field.
///
/// @param at  Where it is.
/// @return The pointer.
static uint8_t* read_pointer(const uint8_t* at) {
    uint8_t* pointer;
    memcpy(&pointer, at, sizeof pointer);
    return pointer;
}

/// Writes a pointer field.
///
/// @param at       Where it is.
/// @param pointer  The pointer.
static void write_pointer(uint8_t* at, const uint8_t* pointer) {
    memcpy(at, &pointer, sizeof pointer);
}

/// Whether a prop or its shadow may be in view.
///
/// @param prop      The prop.
/// @param planes    The camera's frustum.
/// @param from_sun  The direction the light travels.
/// @return True if it may.
static bool may_be_seen(const uint8_t* prop, const float planes[6][4], const float from_sun[3]) {
    float min[3];
    float max[3];
    memcpy(min, prop + PROP_BOX_MIN, sizeof min);
    memcpy(max, prop + PROP_BOX_MAX, sizeof max);
    return wsmod_shadow_reach_may_show(planes, min, max, from_sun);
}

/// Unlinks a prop: the pointer to it now points at the next, which knows it, and its own links are cleared.
///
/// @param prop  The prop.
static void unlink_prop(uint8_t* prop) {
    uint8_t* link = read_pointer(prop + PROP_LINK);
    uint8_t* next = read_pointer(prop + PROP_NEXT);
    if (link) {
        write_pointer(link, next);
    }
    if (next) {
        write_pointer(next + PROP_LINK, link);
    }
    write_pointer(prop + PROP_LINK, nullptr);
    write_pointer(prop + PROP_NEXT, nullptr);
}

/// Walks the list, the next prop read before the prop is unlinked.
WSModCastersDropped wsmod_shadow_casters_drop(uint8_t* scene, const float planes[6][4], const float from_sun[3],
                                              WSModModelSet* unseen) {
    WSModCastersDropped result = {};
    uint8_t* prop = read_pointer(scene + WSMOD_CASTERS_LIST);
    while (prop) {
        uint8_t* next = read_pointer(prop + PROP_NEXT);
        const uint8_t* model = read_pointer(prop + PROP_MODEL);
        result.listed++;
        if (model && !may_be_seen(prop, planes, from_sun) && wsmod_model_set_add(unseen, model, 0)) {
            unlink_prop(prop);
            result.dropped++;
        }
        prop = next;
    }
    return result;
}
