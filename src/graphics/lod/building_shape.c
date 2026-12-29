// building_shape.c - see building_shape.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "building_shape.h"

#include "model_file.h"

#include <stdlib.h>
#include <string.h>

// The file of one with its furniture: a head, with lists counted from its end, one of them the building's name.
static constexpr char FURNISHED_NAME[] = "NGND";
static constexpr size_t FURNISHED_HEAD = 0x50;
static constexpr size_t FURNISHED_BUILDING = 0x28;

// The building's file: a head, with lists counted from its end.
static constexpr char BUILDING_NAME[] = "FEDI";
static constexpr size_t BUILDING_HEAD = 0x170;
static constexpr size_t PIECES_AT = 0x20;
static constexpr size_t LOOKS_AT = 0x40;
static constexpr size_t TEXT_AT = 0x120;
static constexpr size_t NAMES_AT = 0x130; ///< Where each name begins in the text, in characters.

/// A piece's record: its name's number, and 1 if it is seen from outside.
static constexpr size_t PIECE_BYTES = 0x40;
static constexpr size_t PIECE_OUTSIDE = 0x30;

/// A look's: its name, its materials, and its textures, all counted from after the looks' records.
static constexpr size_t LOOK_BYTES = 0x58;
static constexpr size_t LOOK_NAME = 0x08;
static constexpr size_t LOOK_MATERIALS = 0x18;
static constexpr size_t LOOK_TEXTURES = 0x38;
/// What a letter of a look's name is worked into its number with (FUN_1402cb820).
static constexpr uint32_t NAME_FACTOR = 0xaa7f8ea9;

/// A material's: how it is drawn, and its layers, counted from after the materials' records.
static constexpr size_t MATERIAL_BYTES = 0x28;
static constexpr size_t MATERIAL_WAY = 0x0c;
static constexpr size_t MATERIAL_LAYERS = 0x18;

// The file of a piece: the same.
static constexpr char PIECE_NAME[] = "FEDS";
static constexpr size_t PIECE_HEAD = 0x1b0;
static constexpr size_t PLACES_AT = 0x38;
static constexpr size_t POINTS_AT = 0x48;
static constexpr size_t INDICES_AT = 0x58;
static constexpr size_t GROUPS_AT = 0x78;
static constexpr size_t PLACE_BYTES = 3 * sizeof(float);

/// What else a point has: the shares of its first three layers, five bits each, in two bytes that are not together; its
/// place on the textures, two floats of 16 bits; and the share of the fourth layer.
static constexpr size_t POINT_BYTES = 20;
static constexpr size_t POINT_SHARES_LOW = 4;
static constexpr size_t POINT_SHARES_HIGH = 7;
static constexpr size_t POINT_PICTURE = 8;
static constexpr size_t POINT_FOURTH = 16;

/// A group of triangles: what it is for, its first and last index, its material, and the one layer it has: 1 to 4; 0:
/// all of them, by its points' shares.
static constexpr size_t GROUP_BYTES = 0x1c;
static constexpr size_t GROUP_MATERIAL = 0x14;
static constexpr size_t GROUP_LAYER = 0x15;
static constexpr uint32_t GROUP_DRAWN = 2 | 4;

/// What is read of a building.
typedef struct {
    WSModModelFile file;
    WSModFileList materials;
    WSModFileList textures;
} Look;

/// What is read of its outside.
typedef struct {
    WSModModelFile file;
    WSModFileList places;
    WSModFileList points;
    WSModFileList indices;
    WSModFileList groups;
} Outside;

/// Whether a file begins with a name.
///
/// @param file  The file.
/// @param name  The name, of four letters.
/// @return True if so.
static bool begins_with(const WSModModelFile* file, const char* name) {
    return file->size >= 4 && memcmp(file->bytes, name, 4) == 0;
}

/// The name has its end in the file.
bool wsmod_building_furnished(const void* file, const size_t size, uint16_t out[WSMOD_MODEL_NAME_MAX]) {
    const WSModModelFile furnished = {.bytes = file, .size = size};
    WSModFileList name;
    if (!begins_with(&furnished, FURNISHED_NAME) ||
        !wsmod_file_list(&furnished, FURNISHED_BUILDING, FURNISHED_HEAD, sizeof *out, &name) || name.count == 0 ||
        name.count > WSMOD_MODEL_NAME_MAX) {
        return false;
    }
    (void)wsmod_file_copy(&furnished, name.at, out, name.count * sizeof *out);
    return out[0] != 0 && out[name.count - 1] == 0;
}

/// Finds the name of the piece that is seen from outside.
///
/// @param file  The building's file.
/// @param at    Receives where it is.
/// @param most  Receives how many characters there are from there on.
/// @return False if there is none.
static bool find_outside(const WSModModelFile* file, uint64_t* at, uint64_t* most) {
    WSModFileList pieces;
    WSModFileList names;
    WSModFileList text;
    if (!wsmod_file_list(file, PIECES_AT, BUILDING_HEAD, PIECE_BYTES, &pieces) ||
        !wsmod_file_list(file, NAMES_AT, BUILDING_HEAD, sizeof(uint32_t), &names) ||
        !wsmod_file_list(file, TEXT_AT, BUILDING_HEAD, sizeof(uint16_t), &text)) {
        return false;
    }
    for (uint64_t i = 0; i < pieces.count; i++) {
        const uint64_t piece = pieces.at + i * PIECE_BYTES;
        uint32_t outside;
        uint32_t number;
        uint32_t begins;
        (void)wsmod_file_copy(file, piece + PIECE_OUTSIDE, &outside, sizeof outside);
        (void)wsmod_file_copy(file, piece, &number, sizeof number);
        if (outside == 1 && number < names.count) {
            (void)wsmod_file_copy(file, names.at + number * sizeof begins, &begins, sizeof begins);
            if (begins < text.count) {
                *at = text.at + begins * sizeof(uint16_t);
                *most = text.count - begins;
                return true;
            }
        }
    }
    return false;
}

/// The building's without its ending, a dot, the piece's, and the ending.
bool wsmod_building_outside(const void* file, const size_t size, const uint16_t* name,
                            uint16_t out[WSMOD_MODEL_NAME_MAX]) {
    static constexpr uint16_t ending[] = u".i3";
    constexpr size_t ending_length = sizeof ending / sizeof ending[0] - 1;
    const WSModModelFile building = {.bytes = file, .size = size};
    uint64_t at;
    uint64_t most;
    if (!begins_with(&building, BUILDING_NAME) || !find_outside(&building, &at, &most)) {
        return false;
    }
    size_t length = 0;
    while (length < WSMOD_MODEL_NAME_MAX && name[length] != 0) {
        length++;
    }
    if (length <= ending_length || length == WSMOD_MODEL_NAME_MAX) {
        return false;
    }
    length -= ending_length;
    memcpy(out, name, length * sizeof *out);
    out[length] = '.';
    length++;
    for (uint64_t i = 0; i < most; i++) {
        uint16_t letter;
        (void)wsmod_file_copy(&building, at + i * sizeof letter, &letter, sizeof letter);
        if (letter == 0) {
            break;
        }
        if (length + ending_length + 1 >= WSMOD_MODEL_NAME_MAX) {
            return false;
        }
        out[length] = letter;
        length++;
    }
    memcpy(out + length, ending, sizeof ending);
    return true;
}

/// Works a look's number out of its name.
///
/// @param file  The building's file.
/// @param at    Where the name is.
/// @param most  How many characters it has, with its end.
/// @return It.
static uint32_t number_of(const WSModModelFile* file, const uint64_t at, const uint64_t most) {
    uint32_t number = 0;
    for (uint64_t i = 0; i < most; i++) {
        uint16_t letter;
        if (!wsmod_file_copy(file, at + i * sizeof letter, &letter, sizeof letter) || letter == 0) {
            break;
        }
        number = number * NAME_FACTOR + letter;
    }
    return number;
}

/// Finds a building's look.
///
/// @param look    Its number.
/// @param out     Its file; receives the rest.
/// @return False if the file is broken.
static bool find_look(const uint32_t look, Look* out) {
    const WSModModelFile* file = &out->file;
    WSModFileList looks;
    if (!begins_with(file, BUILDING_NAME) ||
        !wsmod_file_list(file, LOOKS_AT, BUILDING_HEAD, LOOK_BYTES, &looks) || looks.count == 0) {
        return false;
    }
    const uint64_t base = wsmod_file_after(&looks, LOOK_BYTES);
    uint64_t record = looks.at;
    for (uint64_t i = 0; i < looks.count && look != 0; i++) {
        WSModFileList name;
        const uint64_t at = looks.at + i * LOOK_BYTES;
        if (wsmod_file_list(file, at + LOOK_NAME, base, sizeof(uint16_t), &name) &&
            number_of(file, name.at, name.count) == look) {
            record = at;
            break;
        }
    }
    return wsmod_file_list(file, record + LOOK_MATERIALS, base, MATERIAL_BYTES, &out->materials) &&
        wsmod_file_list(file, record + LOOK_TEXTURES, base, WSMOD_FILE_TEXTURE_BYTES, &out->textures);
}

/// Reads a material.
///
/// @param look    What has it.
/// @param number  Its number.
/// @param part    Receives its layers.
/// @return False if it does not cover what is behind it.
static bool read_material(const Look* look, const uint64_t number, WSModModelPart* part) {
    const uint64_t record = look->materials.at + number * MATERIAL_BYTES;
    uint32_t way;
    (void)wsmod_file_copy(&look->file, record + MATERIAL_WAY, &way, sizeof way);
    uint64_t list[2];
    (void)wsmod_file_copy(&look->file, record + MATERIAL_LAYERS, list, sizeof list);
    if (way > WSMOD_MOST_WAY || list[1] > look->file.size) {
        return false;
    }
    const WSModFileList records = {
            .count = list[0], .at = wsmod_file_after(&look->materials, MATERIAL_BYTES) + list[1],
        };
    wsmod_file_layers(&look->file, &records, &look->textures, part->layers);
    return true;
}

/// Reads the points, with the shares they have where all layers show.
///
/// @param outside  Their file.
/// @param out      Receives them.
/// @return False if there is no memory for them.
static bool read_points(const Outside* outside, WSModModelShape* out) {
    out->points = calloc(outside->places.count, sizeof *out->points);
    if (!out->points) {
        return false;
    }
    out->point_count = (uint32_t)outside->places.count;
    for (uint32_t i = 0; i < out->point_count; i++) {
        WSModModelPoint* point = &out->points[i];
        uint8_t bytes[POINT_BYTES];
        uint16_t picture[2];
        (void)wsmod_file_copy(&outside->file, outside->places.at + i * PLACE_BYTES, point->place, sizeof point->place);
        (void)wsmod_file_copy(&outside->file, outside->points.at + i * POINT_BYTES, bytes, sizeof bytes);
        memcpy(picture, bytes + POINT_PICTURE, sizeof picture);
        const uint32_t shares = (uint32_t)bytes[POINT_SHARES_HIGH] << 8 | bytes[POINT_SHARES_LOW];
        for (size_t channel = 0; channel < 3; channel++) {
            point->color[channel] = 0.5f;
            point->shares[channel] = (float)(shares >> (10 - 5 * channel) & 31) / 31.0f;
        }
        point->shares[3] = (float)bytes[POINT_FOURTH] / 255.0f;
        point->picture[0] = wsmod_whole_float(picture[0]);
        point->picture[1] = wsmod_whole_float(picture[1]);
    }
    return true;
}

/// Adds a group's triangles to a part.
///
/// @param outside  Its file.
/// @param group    Where its record is.
/// @param part     The part.
/// @param out      The shape it is of.
/// @return False if the group is broken.
static bool add_group(const Outside* outside, const uint64_t group, WSModModelPart* part, WSModModelShape* out) {
    uint32_t range[2]; // the first index and the last
    uint8_t layer;
    (void)wsmod_file_copy(&outside->file, group + sizeof(uint32_t), range, sizeof range);
    (void)wsmod_file_copy(&outside->file, group + GROUP_LAYER, &layer, sizeof layer);
    if (range[1] >= outside->indices.count || range[0] > range[1]) {
        return false;
    }
    const uint32_t count = (range[1] - range[0] + 1) / 3 * 3;
    if (count > outside->indices.count - out->index_count) {
        return false; // they have more together than there are
    }
    for (uint32_t i = 0; i < count; i++) {
        uint32_t index;
        const uint64_t at = outside->indices.at + ((uint64_t)range[0] + i) * sizeof index;
        (void)wsmod_file_copy(&outside->file, at, &index, sizeof index);
        if (index >= out->point_count) {
            return false;
        }
        out->indices[out->index_count + i] = (uint16_t)index;
        for (size_t place = 0; place < WSMOD_MODEL_LAYERS && layer >= 1 && layer <= WSMOD_MODEL_LAYERS; place++) {
            out->points[index].shares[place] = place + 1 == layer ? 1.0f : 0.0f;
        }
    }
    part->count += count;
    out->index_count += count;
    return true;
}

/// Reads all triangles of a material as a part.
///
/// @param look      The building's look.
/// @param outside   Its outside.
/// @param material  The material's number.
/// @param out       Receives it, after the parts it has.
/// @return False if something is broken.
static bool read_part(const Look* look, const Outside* outside, const uint64_t material, WSModModelShape* out) {
    WSModModelPart* part = &out->parts[out->part_count];
    if (!read_material(look, material, part)) {
        return true;
    }
    part->first = out->index_count;
    for (uint64_t i = 0; i < outside->groups.count; i++) {
        const uint64_t group = outside->groups.at + i * GROUP_BYTES;
        uint32_t is_for;
        uint8_t number;
        (void)wsmod_file_copy(&outside->file, group, &is_for, sizeof is_for);
        (void)wsmod_file_copy(&outside->file, group + GROUP_MATERIAL, &number, sizeof number);
        if ((is_for & GROUP_DRAWN) != 0 && number == material && !add_group(outside, group, part, out)) {
            return false;
        }
    }
    if (part->count > 0) {
        wsmod_part_share_out(part, out);
        out->part_count++;
    }
    else {
        memset(part, 0, sizeof *part);
    }
    return true;
}

/// Reads all of it.
///
/// @param look     The building's look.
/// @param outside  The file of its outside; receives its lists.
/// @param out      Receives it, also in part.
/// @return False if something is broken.
static bool read_shape(const Look* look, Outside* outside, WSModModelShape* out) {
    const WSModModelFile* file = &outside->file;
    if (!begins_with(file, PIECE_NAME) ||
        !wsmod_file_list(file, PLACES_AT, PIECE_HEAD, PLACE_BYTES, &outside->places) ||
        !wsmod_file_list(file, POINTS_AT, PIECE_HEAD, POINT_BYTES, &outside->points) ||
        !wsmod_file_list(file, INDICES_AT, PIECE_HEAD, sizeof(uint32_t), &outside->indices) ||
        !wsmod_file_list(file, GROUPS_AT, PIECE_HEAD, GROUP_BYTES, &outside->groups)) {
        return false;
    }
    const uint64_t place_count = outside->places.count;
    const uint64_t index_count = outside->indices.count;
    const bool places_right = place_count > 0 && place_count <= UINT16_MAX + 1 && outside->points.count == place_count;
    const bool indices_right = index_count > 0 && index_count <= UINT32_MAX;
    if (!places_right || !indices_right) {
        return false;
    }
    out->indices = calloc(outside->indices.count, sizeof *out->indices);
    if (!out->indices || !read_points(outside, out)) {
        return false;
    }
    for (uint64_t i = 0; i < look->materials.count && out->part_count < WSMOD_MODEL_PARTS; i++) {
        if (!read_part(look, outside, i, out)) {
            return false;
        }
    }
    return wsmod_shape_measure(out);
}

/// What was read of a broken file is given back.
bool wsmod_building_shape_read(const void* file, const size_t size, const void* outside, const size_t outside_size,
                               const uint32_t look, WSModModelShape* out) {
    memset(out, 0, sizeof *out);
    Look in = {.file = {.bytes = file, .size = size}};
    Outside seen = {.file = {.bytes = outside, .size = outside_size}};
    if (!find_look(look, &in) || !read_shape(&in, &seen, out)) {
        wsmod_model_shape_free(out);
        return false;
    }
    return true;
}
