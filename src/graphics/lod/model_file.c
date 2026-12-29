// model_file.c - see model_file.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "model_file.h"

#include <math.h>
#include <string.h>

/// Where a texture's record has its name's length in characters and its place in the names.
static constexpr size_t TEXTURE_NAME = 0x10;
/// A layer's record: its texture's number (16 bits, below 0: none), and what its alpha is: 0 nothing, 1 and once 3
/// holes, and 5 something faint that is none, its shine most likely.
static constexpr size_t LAYER_BYTES = 0x128;
static constexpr size_t LAYER_ALPHA = 0x08;
static constexpr uint32_t ALPHA_NOTHING = 0;
static constexpr uint32_t ALPHA_SHINE = 5;

/// As far as the file goes.
bool wsmod_file_copy(const WSModModelFile* file, const uint64_t at, void* out, const size_t size) {
    if (at > file->size || size > file->size - at) {
        memset(out, 0, size);
        return false;
    }
    memcpy(out, file->bytes + at, size);
    return true;
}

/// With what it says of itself checked.
bool wsmod_file_list(const WSModModelFile* file, const uint64_t at, const uint64_t base, const size_t bytes,
                     WSModFileList* list) {
    uint64_t said[2];
    if (!wsmod_file_copy(file, at, said, sizeof said) || said[1] > file->size || said[0] > file->size / bytes ||
        base > file->size) {
        return false;
    }
    list->count = said[0];
    list->at = base + said[1];
    return list->at + list->count * bytes <= file->size;
}

/// Rounded up.
uint64_t wsmod_file_after(const WSModFileList* list, const size_t bytes) {
    return (list->at + list->count * bytes + 15) / 16 * 16;
}

/// By its parts.
float wsmod_whole_float(const uint16_t half) {
    const int exponent = half >> 10 & 31;
    const float share = (float)(half & 1023) / 1024.0f;
    const float number = exponent == 0 ? ldexpf(share, -14) : ldexpf(1.0f + share, exponent - 15);
    return half & 0x8000 ? -number : number;
}

/// One after the other.
void wsmod_file_layers(const WSModModelFile* file, const WSModFileList* records, const WSModFileList* textures,
                       WSModModelLayer layers[WSMOD_MODEL_LAYERS]) {
    const uint64_t names_at = wsmod_file_after(textures, WSMOD_FILE_TEXTURE_BYTES);
    for (size_t i = 0; i < WSMOD_MODEL_LAYERS && i < records->count; i++) {
        const uint64_t at = records->at + i * LAYER_BYTES;
        int16_t texture;
        uint32_t alpha;
        uint64_t name[2];
        if (!wsmod_file_copy(file, at, &texture, sizeof texture) ||
            !wsmod_file_copy(file, at + LAYER_ALPHA, &alpha, sizeof alpha) || texture < 0 ||
            (uint64_t)texture >= textures->count) {
            continue;
        }
        const uint64_t name_at = textures->at + (uint64_t)texture * WSMOD_FILE_TEXTURE_BYTES + TEXTURE_NAME;
        (void)wsmod_file_copy(file, name_at, name, sizeof name);
        if (name[0] == 0 || name[0] >= WSMOD_MODEL_NAME_MAX || name[1] > file->size ||
            !wsmod_file_copy(file, names_at + name[1], layers[i].file, (size_t)name[0] * sizeof(uint16_t))) {
            layers[i].file[0] = 0;
            continue;
        }
        layers[i].file[name[0]] = 0;
        layers[i].holes = alpha != ALPHA_NOTHING && alpha != ALPHA_SHINE;
    }
}

/// Adds up how much of a point is of any layer.
///
/// @param point  The point.
/// @return So much.
static float all_shares(const WSModModelPoint* point) {
    float all = 0.0f;
    for (size_t i = 0; i < WSMOD_MODEL_LAYERS; i++) {
        all += point->shares[i];
    }
    return all;
}

/// Point by point.
void wsmod_part_share_out(const WSModModelPart* part, const WSModModelShape* shape) {
    for (uint32_t i = 0; i < part->count; i++) {
        WSModModelPoint* point = &shape->points[shape->indices[part->first + i]];
        size_t there = 0;
        for (size_t k = 0; k < WSMOD_MODEL_LAYERS; k++) {
            const size_t layer = WSMOD_MODEL_LAYERS - 1 - k; // the last first
            if (part->layers[layer].file[0] != 0) {
                there = layer;
            }
            else {
                point->shares[layer] = 0.0f;
            }
        }
        const float all = all_shares(point);
        for (size_t layer = 0; layer < WSMOD_MODEL_LAYERS && all > 0.0f; layer++) {
            point->shares[layer] /= all;
        }
        if (all == 0.0f) {
            point->shares[there] = 1.0f;
        }
    }
}

/// The points of its triangles only.
bool wsmod_shape_measure(WSModModelShape* shape) {
    shape->low = INFINITY;
    shape->high = -INFINITY;
    shape->wide = 0.0f;
    for (uint32_t i = 0; i < shape->index_count; i++) {
        const float* place = shape->points[shape->indices[i]].place;
        shape->low = fminf(shape->low, place[1]);
        shape->high = fmaxf(shape->high, place[1]);
        shape->wide = fmaxf(shape->wide, hypotf(place[0], place[2]));
        for (size_t axis = 0; axis < 3; axis++) {
            shape->min[axis] = i == 0 ? place[axis] : fminf(shape->min[axis], place[axis]);
            shape->max[axis] = i == 0 ? place[axis] : fmaxf(shape->max[axis], place[axis]);
        }
    }
    return shape->high > shape->low && shape->wide > 0.0f;
}
