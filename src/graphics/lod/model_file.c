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
/// The number of a second texture; what says how much of the layer glows (WSModGlowFrom); how strongly, and in what color,
/// both by the hour; and whether that strength counts where a texture says how much.
static constexpr size_t LAYER_SECOND = 0x02;
static constexpr size_t LAYER_GLOW_FROM = 0x10;
static constexpr size_t LAYER_GLOW = 0x60;
static constexpr size_t LAYER_GLOW_COUNTS = 0x9c;
static constexpr size_t LAYER_GLOW_COLOR = 0x108;
static constexpr size_t TRACK_VALUES = 0x10; ///< Where a list by the hour has its values.
static constexpr uint32_t MOST_KEYS = 1024; ///< More is not understood.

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

/// Reads the mean of a list by the hour: what flickers glows half the time.
///
/// @param file    The file.
/// @param at      The list: how many there are, and where its values are,
/// @param base    from here.
/// @param width   How many numbers a value has.
/// @param stride  How far apart two are, in numbers.
/// @param mean    Receives it; left as it is if there are none.
static void read_mean(const WSModModelFile* file, const uint64_t at, const uint64_t base, const size_t width,
                      const size_t stride, float mean[]) {
    uint32_t count;
    uint64_t values;
    if (!wsmod_file_copy(file, at, &count, sizeof count) || count == 0 || count > MOST_KEYS ||
        !wsmod_file_copy(file, at + TRACK_VALUES, &values, sizeof values) || values > file->size) {
        return;
    }
    float sum[4] = {};
    for (uint32_t key = 0; key < count; key++) {
        float value[4];
        if (!wsmod_file_copy(file, base + values + key * stride * sizeof(float), value, width * sizeof(float))) {
            return;
        }
        for (size_t i = 0; i < width; i++) {
            sum[i] += value[i];
        }
    }
    for (size_t i = 0; i < width; i++) {
        mean[i] = sum[i] / (float)count;
    }
}

/// Reads the name of a texture.
///
/// @param file      The file.
/// @param textures  Its textures.
/// @param number    Which.
/// @param name      Receives it; empty if there is none.
/// @return False if so.
static bool read_name(const WSModModelFile* file, const WSModFileList* textures, const int16_t number,
                      uint16_t name[WSMOD_MODEL_NAME_MAX]) {
    name[0] = 0;
    if (number < 0 || (uint64_t)number >= textures->count) {
        return false;
    }
    const uint64_t names_at = wsmod_file_after(textures, WSMOD_FILE_TEXTURE_BYTES);
    const uint64_t name_at = textures->at + (uint64_t)number * WSMOD_FILE_TEXTURE_BYTES + TEXTURE_NAME;
    uint64_t place[2]; // how long it is, and where
    (void)wsmod_file_copy(file, name_at, place, sizeof place);
    if (place[0] == 0 || place[0] >= WSMOD_MODEL_NAME_MAX || place[1] > file->size ||
        !wsmod_file_copy(file, names_at + place[1], name, (size_t)place[0] * sizeof(uint16_t))) {
        name[0] = 0;
        return false;
    }
    name[place[0]] = 0;
    return true;
}

/// Reads how much of a layer glows, and in what color.
///
/// @param file      The file.
/// @param at        The layer's record.
/// @param base      Where its lists' places count from.
/// @param textures  The file's textures.
/// @param layer     Receives it.
static void read_glow(const WSModModelFile* file, const uint64_t at, const uint64_t base, const WSModFileList* textures,
                      WSModModelLayer* layer) {
    uint32_t from;
    uint32_t counts;
    int16_t second;
    layer->glow = 0.0f;
    if (!wsmod_file_copy(file, at + LAYER_GLOW_FROM, &from, sizeof from) || from > WSMOD_GLOW_NOT_RED ||
        !wsmod_file_copy(file, at + LAYER_GLOW_COUNTS, &counts, sizeof counts) ||
        !wsmod_file_copy(file, at + LAYER_SECOND, &second, sizeof second)) {
        return;
    }
    layer->glow_from = (WSModGlowFrom)from;
    if (from >= WSMOD_GLOW_BLUE && !read_name(file, textures, second, layer->glow_file)) {
        return;
    }
    if (from == WSMOD_GLOW_EVEN || counts != 0) {
        read_mean(file, at + LAYER_GLOW, base, 1, 1, &layer->glow);
    }
    else {
        layer->glow = 1.0f;
    }
    for (size_t i = 0; i < 3; i++) {
        layer->glow_color[i] = 1.0f;
    }
    read_mean(file, at + LAYER_GLOW_COLOR, base, 3, 4, layer->glow_color);
}

/// One after the other.
void wsmod_file_layers(const WSModModelFile* file, const WSModFileList* records, const WSModFileList* textures,
                       WSModModelLayer layers[WSMOD_MODEL_LAYERS]) {
    const uint64_t lists_at = wsmod_file_after(records, LAYER_BYTES);
    for (size_t i = 0; i < WSMOD_MODEL_LAYERS && i < records->count; i++) {
        const uint64_t at = records->at + i * LAYER_BYTES;
        int16_t texture;
        uint32_t alpha;
        if (!wsmod_file_copy(file, at, &texture, sizeof texture) ||
            !wsmod_file_copy(file, at + LAYER_ALPHA, &alpha, sizeof alpha) ||
            !read_name(file, textures, texture, layers[i].file)) {
            continue;
        }
        layers[i].holes = alpha != ALPHA_NOTHING && alpha != ALPHA_SHINE;
        read_glow(file, at, lists_at, textures, &layers[i]);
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
