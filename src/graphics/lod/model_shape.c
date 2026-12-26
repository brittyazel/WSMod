// model_shape.c - see model_shape.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "model_shape.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// The file: a head, whose lists each have a count and a place, counted from the head's end (both 64 bits).
static constexpr char MODEL_NAME[] = "LDOM";
static constexpr size_t HEAD_BYTES = 0x630;
static constexpr size_t TEXTURES_AT = 0x1c0;
static constexpr size_t MATERIALS_AT = 0x1f0;
static constexpr size_t GEOMETRY_AT = 0x250;

/// A texture's record: its name's length in characters and its place in the names after the records.
static constexpr size_t TEXTURE_BYTES = 0x20;
static constexpr size_t TEXTURE_NAME = 0x10;
/// A material's: how it is drawn, and its layers, whose records come after the materials'.
static constexpr size_t MATERIAL_BYTES = 0x30;
static constexpr size_t MATERIAL_WAY = 0x14;
/// The ways: solid, with holes, and one that a few whole rocks have. The others are lights, webs and the like, which
/// are laid over what is there.
static constexpr uint32_t MOST_WAY = 2;
static constexpr size_t MATERIAL_LAYERS = 0x20;
/// A layer's: its texture's number (16 bits, below 0: none), and what its alpha is: 0 nothing, 1 and once 3 holes, and
/// 5 something faint that is none, its shine most likely.
static constexpr size_t LAYER_BYTES = 0x128;
static constexpr size_t LAYER_ALPHA = 0x08;
static constexpr uint32_t ALPHA_NOTHING = 0;
static constexpr uint32_t ALPHA_SHINE = 5;

/// The geometry's: how many points, how many bytes one has, what each of its fields is and where in a point; the
/// indices; and the parts. The points come after it, and the rest is counted from there.
static constexpr size_t GEOMETRY_BYTES = 0xd0;
static constexpr size_t GEOMETRY_POINTS = 0x18;
static constexpr size_t GEOMETRY_STRIDE = 0x1c;
static constexpr size_t GEOMETRY_KINDS = 0x20;
static constexpr size_t GEOMETRY_PLACES = 0x2b;
static constexpr size_t GEOMETRY_INDICES = 0x68;
static constexpr size_t GEOMETRY_INDEX_BYTES = 0x6c;
static constexpr size_t GEOMETRY_INDICES_AT = 0x78;
static constexpr size_t GEOMETRY_PARTS = 0x80;

/// Which of a point's fields are used, and what kinds there are of them.
static constexpr size_t FIELD_PLACE = 0;
static constexpr size_t FIELD_COLOR = 6;
static constexpr size_t FIELD_SHARES = 7;
static constexpr size_t FIELD_PICTURE = 8;
static constexpr uint8_t KIND_NONE = 0;
static constexpr uint8_t KIND_FLOATS = 1; ///< Three.
static constexpr uint8_t KIND_SHORTS = 2; ///< Three of 16 bits, in 1/1024 m.
static constexpr uint8_t KIND_BYTES = 4; ///< Four.
static constexpr uint8_t KIND_HALVES = 5; ///< Two floats of 16 bits.
static constexpr float SHORTS_A_METRE = 1024.0f;

/// A part's record: its first index and point, how many it has of each, its material's number, and what it is for.
static constexpr size_t PART_BYTES = 0x70;
static constexpr size_t PART_MATERIAL = 0x16;
static constexpr size_t PART_FLAGS = 0x38;
static constexpr uint8_t NOT_DRAWN = 2;

/// Bytes, and where they end.
typedef struct {
    const uint8_t* bytes;
    size_t size;
} Bytes;

/// Copies some of a file.
///
/// @param file  The file.
/// @param at    Where from.
/// @param out   Receives it; zeros if it is not all there.
/// @param size  How much.
/// @return False if it is not.
static bool copy(const Bytes* file, const uint64_t at, void* out, const size_t size) {
    if (at > file->size || size > file->size - at) {
        memset(out, 0, size);
        return false;
    }
    memcpy(out, file->bytes + at, size);
    return true;
}

/// Finds a list of the head's.
///
/// @param file   The file.
/// @param at     Where the head has it.
/// @param bytes  How many bytes one of its records has.
/// @param count  Receives how many it has.
/// @param place  Receives where it is.
/// @return False if it is not all in the file.
static bool find_list(const Bytes* file, const size_t at, const size_t bytes, uint64_t* count, uint64_t* place) {
    uint64_t list[2];
    if (!copy(file, at, list, sizeof list) || list[1] > file->size || list[0] > file->size / bytes) {
        return false;
    }
    *count = list[0];
    *place = HEAD_BYTES + list[1];
    return *place + *count * bytes <= file->size;
}

/// The next place that is a multiple of 16: what comes after records begins there.
///
/// @param at  A place.
/// @return It.
static uint64_t aligned(const uint64_t at) {
    return (at + 15) / 16 * 16;
}

/// Turns a float of 16 bits into one of 32.
///
/// @param half  It.
/// @return The same number.
static float whole_float(const uint16_t half) {
    const int exponent = half >> 10 & 31;
    const float share = (float)(half & 1023) / 1024.0f;
    const float number = exponent == 0 ? ldexpf(share, -14) : ldexpf(1.0f + share, exponent - 15);
    return half & 0x8000 ? -number : number;
}

/// Reads the layers of a material.
///
/// @param file      The file.
/// @param material  Its number.
/// @param layers    Receives them; those that are not there stay empty.
/// @param shows     Receives whether it covers what is behind it.
/// @return False if there is no such material.
static bool read_layers(const Bytes* file, const uint16_t material, WSModModelLayer layers[WSMOD_MODEL_LAYERS],
                        bool* shows) {
    uint64_t materials;
    uint64_t materials_at;
    uint64_t textures;
    uint64_t textures_at;
    if (!find_list(file, MATERIALS_AT, MATERIAL_BYTES, &materials, &materials_at) || material >= materials ||
        !find_list(file, TEXTURES_AT, TEXTURE_BYTES, &textures, &textures_at)) {
        return false;
    }
    const uint64_t names_at = aligned(textures_at + textures * TEXTURE_BYTES);
    uint32_t drawn;
    (void)copy(file, materials_at + material * MATERIAL_BYTES + MATERIAL_WAY, &drawn, sizeof drawn);
    *shows = drawn <= MOST_WAY;
    uint64_t list[2];
    (void)copy(file, materials_at + material * MATERIAL_BYTES + MATERIAL_LAYERS, list, sizeof list);
    const uint64_t first = aligned(materials_at + materials * MATERIAL_BYTES) + list[1];
    for (size_t i = 0; i < WSMOD_MODEL_LAYERS && i < list[0]; i++) {
        const uint64_t at = first + i * LAYER_BYTES;
        int16_t texture;
        uint32_t alpha;
        uint64_t name[2];
        if (list[1] > file->size || !copy(file, at, &texture, sizeof texture) ||
            !copy(file, at + LAYER_ALPHA, &alpha, sizeof alpha) || texture < 0 || (uint64_t)texture >= textures) {
            continue;
        }
        (void)copy(file, textures_at + (uint64_t)texture * TEXTURE_BYTES + TEXTURE_NAME, name, sizeof name);
        if (name[0] == 0 || name[0] >= WSMOD_MODEL_NAME_MAX || name[1] > file->size ||
            !copy(file, names_at + name[1], layers[i].file, (size_t)name[0] * sizeof(uint16_t))) {
            layers[i].file[0] = 0;
            continue;
        }
        layers[i].file[name[0]] = 0;
        layers[i].holes = alpha != ALPHA_NOTHING && alpha != ALPHA_SHINE;
    }
    return true;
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

/// Reads a point.
///
/// @param bytes   Its bytes.
/// @param kinds   What each field is.
/// @param places  Where in a point.
/// @param out     Receives it.
/// @return False if it is clear: not seen where its part has holes.
static bool read_point(const uint8_t* bytes, const uint8_t* kinds, const uint8_t* places, WSModModelPoint* out) {
    if (kinds[FIELD_PLACE] == KIND_FLOATS) {
        memcpy(out->place, bytes + places[FIELD_PLACE], sizeof out->place);
    }
    else {
        int16_t shorts[3];
        memcpy(shorts, bytes + places[FIELD_PLACE], sizeof shorts);
        for (size_t i = 0; i < 3; i++) {
            out->place[i] = (float)shorts[i] / SHORTS_A_METRE;
        }
    }
    uint16_t halves[2];
    memcpy(halves, bytes + places[FIELD_PICTURE], sizeof halves);
    out->picture[0] = whole_float(halves[0]);
    out->picture[1] = whole_float(halves[1]);
    uint8_t color[4] = {128, 128, 128, 255}; // blue, green, red
    uint8_t shares[4] = {0, 0, 255, 0}; // of the third layer, the second, the first and the fourth
    if (kinds[FIELD_COLOR] == KIND_BYTES) {
        memcpy(color, bytes + places[FIELD_COLOR], sizeof color);
    }
    if (kinds[FIELD_SHARES] == KIND_BYTES) {
        memcpy(shares, bytes + places[FIELD_SHARES], sizeof shares);
    }
    static constexpr size_t FROM[4] = {2, 1, 0, 3};
    for (size_t i = 0; i < 3; i++) {
        out->color[i] = (float)color[FROM[i]] / 255.0f;
    }
    for (size_t i = 0; i < WSMOD_MODEL_LAYERS; i++) {
        out->shares[i] = (float)shares[FROM[i]] / 255.0f;
    }
    return color[3] > 0;
}

/// How many bytes a field of a kind has.
///
/// @param kind  The kind.
/// @return So many, or SIZE_MAX for one that is not used here.
static size_t kind_bytes(const uint8_t kind) {
    switch (kind) {
    case KIND_NONE:
        return 0;
    case KIND_FLOATS:
        return 12;
    case KIND_SHORTS:
        return 6;
    case KIND_BYTES:
    case KIND_HALVES:
        return 4;
    default:
        return SIZE_MAX;
    }
}

/// Reads all points.
///
/// @param file  The file.
/// @param at    Where the geometry's record is.
/// @param base  Where the points are.
/// @param out   Receives them.
/// @param seen  Receives for each whether it is not clear; free it.
/// @return False if they are not all there or of another kind.
static bool read_points(const Bytes* file, const uint64_t at, const uint64_t base, WSModModelShape* out,
                        bool** seen) {
    uint32_t count;
    uint16_t stride;
    uint8_t kinds[11];
    uint8_t places[11];
    if (!copy(file, at + GEOMETRY_POINTS, &count, sizeof count) ||
        !copy(file, at + GEOMETRY_STRIDE, &stride, sizeof stride) ||
        !copy(file, at + GEOMETRY_KINDS, kinds, sizeof kinds) ||
        !copy(file, at + GEOMETRY_PLACES, places, sizeof places) || count == 0 || count > UINT16_MAX ||
        base > file->size || (uint64_t)count * stride > file->size - base ||
        (kinds[FIELD_PLACE] != KIND_FLOATS && kinds[FIELD_PLACE] != KIND_SHORTS) ||
        kinds[FIELD_PICTURE] != KIND_HALVES) {
        return false;
    }
    constexpr size_t used[] = {FIELD_PLACE, FIELD_COLOR, FIELD_SHARES, FIELD_PICTURE};
    for (size_t i = 0; i < sizeof used / sizeof used[0]; i++) {
        const size_t bytes = kind_bytes(kinds[used[i]]);
        if (bytes > stride || places[used[i]] > stride - bytes) {
            return false;
        }
    }
    out->points = calloc(count, sizeof *out->points);
    *seen = calloc(count, sizeof **seen);
    if (!out->points || !*seen) {
        return false;
    }
    out->point_count = count;
    for (uint32_t i = 0; i < count; i++) {
        (*seen)[i] = read_point(file->bytes + base + (uint64_t)i * stride, kinds, places, &out->points[i]);
    }
    return true;
}

/// Gives the shares of layers that a part does not have to those it has. A material of one layer pays no heed to them.
///
/// @param part   The part.
/// @param shape  The shape it is of.
static void share_out(const WSModModelPart* part, const WSModModelShape* shape) {
    for (uint32_t i = 0; i < part->count; i++) {
        WSModModelPoint* point = &shape->points[shape->indices[part->first + i]];
        size_t there = 0;
        for (size_t layer = WSMOD_MODEL_LAYERS; layer-- > 0;) {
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

/// Whether a part has holes in any of its layers.
///
/// @param part  The part.
/// @return True if so.
static bool has_holes(const WSModModelPart* part) {
    bool holes = false;
    for (size_t i = 0; i < WSMOD_MODEL_LAYERS; i++) {
        holes = holes || part->layers[i].holes;
    }
    return holes;
}

/// Reads a part's layers and triangles. A triangle whose points are all clear is not seen, but only where there are
/// holes: solid parts have something else there, and some rocks are clear all over.
///
/// @param file     The file.
/// @param record   Where its record is.
/// @param indices  Where all indices are.
/// @param all      How many there are.
/// @param seen     For each point whether it is not clear.
/// @param out      Receives it, after the parts it has.
/// @return False if it is broken.
static bool read_part(const Bytes* file, const uint64_t record, const uint64_t indices, const uint32_t all,
                      const bool* seen, WSModModelShape* out) {
    uint32_t numbers[4]; // the first index, the first point, how many of each
    uint16_t material;
    uint8_t flags;
    if (!copy(file, record, numbers, sizeof numbers) ||
        !copy(file, record + PART_MATERIAL, &material, sizeof material) ||
        !copy(file, record + PART_FLAGS, &flags, sizeof flags) || numbers[0] > all || numbers[2] > all - numbers[0]) {
        return false;
    }
    if (flags & NOT_DRAWN || numbers[2] == 0) {
        return true;
    }
    if (out->part_count == WSMOD_MODEL_PARTS || numbers[2] % 3 != 0 || numbers[2] > all - out->index_count) {
        return false;
    }
    WSModModelPart* part = &out->parts[out->part_count];
    part->first = out->index_count;
    bool covers;
    if (!read_layers(file, material, part->layers, &covers)) {
        return false;
    }
    if (!covers) {
        memset(part, 0, sizeof *part);
        return true;
    }
    const bool solid = !has_holes(part);
    bool shows = false; // of the triangle being read
    for (uint32_t i = 0; i < numbers[2]; i++) {
        uint16_t index;
        (void)copy(file, indices + ((uint64_t)numbers[0] + i) * sizeof index, &index, sizeof index);
        const uint64_t point = (uint64_t)numbers[1] + index;
        if (point >= out->point_count) {
            return false;
        }
        out->indices[part->first + part->count + i % 3] = (uint16_t)point;
        shows = (i % 3 != 0 && shows) || solid || seen[point];
        if (i % 3 == 2 && shows) {
            part->count += 3;
        }
    }
    out->index_count += part->count;
    out->part_count++;
    share_out(part, out);
    return true;
}

/// Works out how far a shape reaches, by the points its triangles have.
///
/// @param shape  The shape.
/// @return False if it has no size.
static bool measure(WSModModelShape* shape) {
    shape->low = INFINITY;
    shape->high = -INFINITY;
    shape->wide = 0.0f;
    for (uint32_t i = 0; i < shape->index_count; i++) {
        const float* place = shape->points[shape->indices[i]].place;
        shape->low = fminf(shape->low, place[1]);
        shape->high = fmaxf(shape->high, place[1]);
        shape->wide = fmaxf(shape->wide, hypotf(place[0], place[2]));
        for (size_t c = 0; c < 3; c++) {
            shape->min[c] = i == 0 ? place[c] : fminf(shape->min[c], place[c]);
            shape->max[c] = i == 0 ? place[c] : fmaxf(shape->max[c], place[c]);
        }
    }
    return shape->high > shape->low && shape->wide > 0.0f;
}

/// Reads everything of a shape.
///
/// @param file  The file.
/// @param out   Receives it, also in part.
/// @param seen  Receives for each point whether it is not clear; free it.
/// @return False if it is broken.
static bool read_shape(const Bytes* file, WSModModelShape* out, bool** seen) {
    uint64_t count;
    uint64_t at;
    char name[4];
    if (!copy(file, 0, name, sizeof name) || memcmp(name, MODEL_NAME, sizeof name) != 0 ||
        !find_list(file, GEOMETRY_AT, GEOMETRY_BYTES, &count, &at) || count == 0) {
        return false;
    }
    const uint64_t base = aligned(at + GEOMETRY_BYTES);
    uint32_t indices;
    uint8_t index_bytes;
    uint64_t indices_at;
    uint64_t parts[2];
    if (!read_points(file, at, base, out, seen) || !copy(file, at + GEOMETRY_INDICES, &indices, sizeof indices) ||
        !copy(file, at + GEOMETRY_INDEX_BYTES, &index_bytes, sizeof index_bytes) ||
        !copy(file, at + GEOMETRY_INDICES_AT, &indices_at, sizeof indices_at) ||
        !copy(file, at + GEOMETRY_PARTS, parts, sizeof parts) || index_bytes != sizeof(uint16_t) || indices == 0 ||
        indices_at > file->size - base || indices > (file->size - base - indices_at) / sizeof(uint16_t) ||
        parts[1] > file->size || parts[0] > file->size / PART_BYTES) {
        return false;
    }
    out->indices = calloc(indices, sizeof *out->indices);
    if (!out->indices) {
        return false;
    }
    for (uint64_t i = 0; i < parts[0]; i++) {
        if (!read_part(file, base + parts[1] + i * PART_BYTES, base + indices_at, indices, *seen, out)) {
            return false;
        }
    }
    return measure(out);
}

/// Reads it, and gives back what there is of a broken one.
bool wsmod_model_shape_read(const void* file, const size_t size, WSModModelShape* out) {
    memset(out, 0, sizeof *out);
    const Bytes bytes = {.bytes = file, .size = size};
    bool* seen = nullptr;
    const bool read = read_shape(&bytes, out, &seen);
    free(seen);
    if (!read) {
        wsmod_model_shape_free(out);
        return false;
    }
    return true;
}

/// Its two arrays.
void wsmod_model_shape_free(WSModModelShape* shape) {
    free(shape->points);
    free(shape->indices);
    shape->points = nullptr;
    shape->indices = nullptr;
}
