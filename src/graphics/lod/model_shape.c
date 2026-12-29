// model_shape.c - see model_shape.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "model_shape.h"

#include "model_file.h"
#include "model_pose.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// The file: a head, whose lists each have a count and a place, counted from the head's end (both 64 bits).
static constexpr char MODEL_NAME[] = "LDOM";
static constexpr size_t HEAD_BYTES = 0x630;
static constexpr size_t TEXTURES_AT = 0x1c0;
static constexpr size_t MATERIALS_AT = 0x1f0;
static constexpr size_t GEOMETRY_AT = 0x250;

/// A material's: how it is drawn, and its layers, whose records come after the materials'.
static constexpr size_t MATERIAL_BYTES = 0x30;
static constexpr size_t MATERIAL_WAY = 0x14;
static constexpr size_t MATERIAL_LAYERS = 0x20;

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
static constexpr size_t FIELD_BONES = 4;
static constexpr size_t FIELD_BONE_SHARES = 5;
static constexpr size_t FIELD_COLOR = 6;
static constexpr size_t FIELD_SHARES = 7;
static constexpr size_t FIELD_PICTURE = 8;
static constexpr uint8_t KIND_NONE = 0;
static constexpr uint8_t KIND_FLOATS = 1; ///< Three.
static constexpr uint8_t KIND_SHORTS = 2; ///< Three of 16 bits, in 1/1024 m.
static constexpr uint8_t KIND_BYTES = 4; ///< Four.
static constexpr uint8_t KIND_HALVES = 5; ///< Two floats of 16 bits.
static constexpr float SHORTS_A_METER = 1024.0f;

/// A part's record: its first index and point, how many it has of each, its material's number, and what it is for.
static constexpr size_t PART_BYTES = 0x70;
static constexpr size_t PART_MATERIAL = 0x16;
static constexpr size_t PART_FLAGS = 0x38;
static constexpr uint8_t NOT_DRAWN = 2;

/// Reads the layers of a material.
///
/// @param file      The file.
/// @param material  Its number.
/// @param layers    Receives them; those that are not there stay empty.
/// @param shows     Receives whether it covers what is behind it.
/// @return False if there is no such material.
static bool read_layers(const WSModModelFile* file, const uint16_t material,
                        WSModModelLayer layers[WSMOD_MODEL_LAYERS], bool* shows) {
    WSModFileList materials;
    WSModFileList textures;
    if (!wsmod_file_list(file, MATERIALS_AT, HEAD_BYTES, MATERIAL_BYTES, &materials) || material >= materials.count ||
        !wsmod_file_list(file, TEXTURES_AT, HEAD_BYTES, WSMOD_FILE_TEXTURE_BYTES, &textures)) {
        return false;
    }
    const uint64_t record = materials.at + material * MATERIAL_BYTES;
    uint32_t way;
    (void)wsmod_file_copy(file, record + MATERIAL_WAY, &way, sizeof way);
    *shows = way <= WSMOD_MOST_WAY;
    uint64_t list[2];
    (void)wsmod_file_copy(file, record + MATERIAL_LAYERS, list, sizeof list);
    if (list[1] <= file->size) {
        const WSModFileList records = {
                .count = list[0], .at = wsmod_file_after(&materials, MATERIAL_BYTES) + list[1],
            };
        wsmod_file_layers(file, &records, &textures, layers);
    }
    return true;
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
            out->place[i] = (float)shorts[i] / SHORTS_A_METER;
        }
    }
    uint16_t halves[2];
    memcpy(halves, bytes + places[FIELD_PICTURE], sizeof halves);
    out->picture[0] = wsmod_whole_float(halves[0]);
    out->picture[1] = wsmod_whole_float(halves[1]);
    uint8_t color[4] = {128, 128, 128, 255}; // blue, green, red
    uint8_t shares[4] = {0, 0, 255, 0}; // of the third layer, the second, the first, and the fourth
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
static bool read_points(const WSModModelFile* file, const uint64_t at, const uint64_t base, WSModModelShape* out,
                        bool** seen) {
    uint32_t count;
    uint16_t stride;
    uint8_t kinds[11];
    uint8_t places[11];
    if (!wsmod_file_copy(file, at + GEOMETRY_POINTS, &count, sizeof count) ||
        !wsmod_file_copy(file, at + GEOMETRY_STRIDE, &stride, sizeof stride) ||
        !wsmod_file_copy(file, at + GEOMETRY_KINDS, kinds, sizeof kinds) ||
        !wsmod_file_copy(file, at + GEOMETRY_PLACES, places, sizeof places)) {
        return false;
    }
    const bool count_right = count > 0 && count <= UINT16_MAX;
    const bool all_there = base <= file->size && (uint64_t)count * stride <= file->size - base;
    const bool place_known = kinds[FIELD_PLACE] == KIND_FLOATS || kinds[FIELD_PLACE] == KIND_SHORTS;
    const bool picture_known = kinds[FIELD_PICTURE] == KIND_HALVES;
    if (!count_right || !all_there || !place_known || !picture_known) {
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
static bool read_part(const WSModModelFile* file, const uint64_t record, const uint64_t indices, const uint32_t all,
                      const bool* seen, WSModModelShape* out) {
    uint32_t numbers[4]; // the first index, the first point, how many of each
    uint16_t material;
    uint8_t flags;
    if (!wsmod_file_copy(file, record, numbers, sizeof numbers) ||
        !wsmod_file_copy(file, record + PART_MATERIAL, &material, sizeof material) ||
        !wsmod_file_copy(file, record + PART_FLAGS, &flags, sizeof flags)) {
        return false;
    }
    if (numbers[0] > all || numbers[2] > all - numbers[0]) {
        return false; // it goes on past the last index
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
        (void)wsmod_file_copy(file, indices + ((uint64_t)numbers[0] + i) * sizeof index, &index, sizeof index);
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
    wsmod_part_share_out(part, out);
    return true;
}

/// Has the points stand as the game has them, if they are fastened to bones.
///
/// @param file   The file.
/// @param at     Where the geometry's record is.
/// @param base   Where the points are.
/// @param parts  How many parts there are, and where their records are, counted from there.
/// @param out    The points.
static void pose_points(const WSModModelFile* file, const uint64_t at, const uint64_t base, const uint64_t parts[2],
                        WSModModelShape* out) {
    uint16_t stride;
    uint8_t kinds[11];
    uint8_t places[11];
    (void)wsmod_file_copy(file, at + GEOMETRY_STRIDE, &stride, sizeof stride);
    (void)wsmod_file_copy(file, at + GEOMETRY_KINDS, kinds, sizeof kinds);
    (void)wsmod_file_copy(file, at + GEOMETRY_PLACES, places, sizeof places);
    if (kinds[FIELD_BONES] != KIND_BYTES) {
        return;
    }
    const WSModFastened fastened = {
            .points_at = base, .stride = stride, .bones_in = places[FIELD_BONES],
            .shares_in = places[FIELD_BONE_SHARES], .has_shares = kinds[FIELD_BONE_SHARES] == KIND_BYTES,
            .parts = {.count = parts[0], .at = base + parts[1]}, .part_bytes = PART_BYTES,
        };
    wsmod_model_pose(file, &fastened, out);
}

/// Reads everything of a shape.
///
/// @param file  The file.
/// @param out   Receives it, also in part.
/// @param seen  Receives for each point whether it is not clear; free it.
/// @return False if it is broken.
static bool read_shape(const WSModModelFile* file, WSModModelShape* out, bool** seen) {
    WSModFileList geometry;
    char name[4];
    if (!wsmod_file_copy(file, 0, name, sizeof name) || memcmp(name, MODEL_NAME, sizeof name) != 0 ||
        !wsmod_file_list(file, GEOMETRY_AT, HEAD_BYTES, GEOMETRY_BYTES, &geometry) || geometry.count == 0) {
        return false;
    }
    geometry.count = 1; // the first is the one that is drawn
    const uint64_t at = geometry.at;
    const uint64_t base = wsmod_file_after(&geometry, GEOMETRY_BYTES);
    uint32_t indices;
    uint8_t index_bytes;
    uint64_t indices_at;
    uint64_t parts[2];
    if (!read_points(file, at, base, out, seen) ||
        !wsmod_file_copy(file, at + GEOMETRY_INDICES, &indices, sizeof indices) ||
        !wsmod_file_copy(file, at + GEOMETRY_INDEX_BYTES, &index_bytes, sizeof index_bytes) ||
        !wsmod_file_copy(file, at + GEOMETRY_INDICES_AT, &indices_at, sizeof indices_at) ||
        !wsmod_file_copy(file, at + GEOMETRY_PARTS, parts, sizeof parts)) {
        return false;
    }
    // read_points has seen that `base` is in the file
    const uint64_t after_base = file->size - base;
    const bool indices_there = indices > 0 && indices_at <= after_base &&
        indices <= (after_base - indices_at) / sizeof(uint16_t);
    const bool parts_there = parts[1] <= file->size && parts[0] <= file->size / PART_BYTES;
    if (index_bytes != sizeof(uint16_t) || !indices_there || !parts_there) {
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
    pose_points(file, at, base, parts, out);
    return wsmod_shape_measure(out) && wsmod_model_in_box(file, out);
}

/// Reads it, and gives back what there is of a broken one.
bool wsmod_model_shape_read(const void* file, const size_t size, WSModModelShape* out) {
    memset(out, 0, sizeof *out);
    const WSModModelFile bytes = {.bytes = file, .size = size};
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
