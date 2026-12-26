// test_building_shape.c - host unit tests of `lod`'s `building_shape`, on files made up here
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lod/building_shape.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/// A file that is made.
typedef struct {
    uint8_t bytes[8192];
    size_t size;
} Made;

static constexpr size_t BUILDING = 0x170;
static constexpr size_t PIECE = 0x1b0;
static constexpr uint32_t BLUE = 0x620f2fee; ///< What the game makes of "Galeras_Blue".
static const uint16_t MILL[] = u"Art\\Mill.i3";
static Made g_building;
static Made g_outside;

/// Writes into a file.
///
/// @param file  The file.
/// @param at    Where.
/// @param data  What.
/// @param size  How much.
static void put(Made* file, const size_t at, const void* data, const size_t size) {
    CHECK(at + size <= sizeof file->bytes);
    memcpy(file->bytes + at, data, size);
    file->size = at + size > file->size ? at + size : file->size;
}

/// Writes a list's count and place.
///
/// @param file   The file.
/// @param at     Where.
/// @param count  The count.
/// @param place  The place.
static void put_list(Made* file, const size_t at, const uint64_t count, const uint64_t place) {
    const uint64_t list[2] = {count, place};
    put(file, at, list, sizeof list);
}

/// Writes a look: two materials, the first of two layers, the second of one, and three textures.
///
/// @param at       Where its record is.
/// @param base     What its lists are counted from.
/// @param to       Where they go, from there on.
/// @param name     Its name.
/// @param letters  How many letters that has, with its end.
/// @param first    Its first texture's name: four letters.
static void put_look(const size_t at, const size_t base, const size_t to, const uint16_t* name, const size_t letters,
                     const uint16_t* first) {
    Made* file = &g_building;
    put_list(file, at + 0x08, letters, to);
    put(file, base + to, name, letters * sizeof *name);
    put_list(file, at + 0x18, 2, to + 0x40);
    const size_t materials = base + to + 0x40;
    const size_t layers = materials + 0x50;
    put_list(file, materials + 0x18, 2, 0);
    put_list(file, materials + 0x28 + 0x18, 1, 2 * 0x128);
    const int16_t numbers[3] = {0, 1, 2};
    const uint32_t alphas[3] = {0, 1, 5};
    for (size_t i = 0; i < 3; i++) {
        put(file, layers + i * 0x128, &numbers[i], sizeof numbers[i]);
        put(file, layers + i * 0x128 + 8, &alphas[i], sizeof alphas[i]);
    }
    put_list(file, at + 0x38, 3, to + 0x500);
    const size_t textures = base + to + 0x500;
    const uint16_t* const names[3] = {first, u"Moss", u"Roof"};
    for (size_t i = 0; i < 3; i++) {
        put_list(file, textures + i * 0x20 + 0x10, 5, i * 16);
        put(file, textures + 0x60 + i * 16, names[i], 5 * sizeof(uint16_t));
    }
}

/// Makes a building of two looks and two pieces; the second piece is seen from outside.
static void make_building() {
    Made* file = &g_building;
    memset(file, 0, sizeof *file);
    put(file, 0, "FEDI", 4);
    put_list(file, 0x20, 2, 0);
    const uint32_t pieces[2] = {2, 1}; // their names' numbers
    const uint32_t outside = 1;
    put(file, BUILDING, &pieces[0], sizeof pieces[0]);
    put(file, BUILDING + 0x40, &pieces[1], sizeof pieces[1]);
    put(file, BUILDING + 0x40 + 0x30, &outside, sizeof outside);
    static const uint16_t text[] = u"Mill\0Out\0In";
    const uint32_t begins[3] = {0, 5, 9};
    put_list(file, 0x120, sizeof text / sizeof text[0], 0x80);
    put(file, BUILDING + 0x80, text, sizeof text);
    put_list(file, 0x130, 3, 0xa0);
    put(file, BUILDING + 0xa0, begins, sizeof begins);
    put_list(file, 0x40, 2, 0x100);
    const size_t looks = BUILDING + 0x100;
    put_look(looks, looks + 0xb0, 0, u"Default_Pass", 13, u"Wall");
    put_look(looks + 0x58, looks + 0xb0, 0x800, u"Galeras_Blue", 13, u"Blue");
}

/// Makes its outside: five points; a triangle of the first layer, one of both, one that is not drawn, and one of the
/// second material.
static void make_outside() {
    Made* file = &g_outside;
    memset(file, 0, sizeof *file);
    put(file, 0, "FEDS", 4);
    static const float places[5][3] = {{-1, -2, 0}, {3, 0, 0}, {0, 5, 0}, {0, 0, 4}, {50, 50, 50}};
    put_list(file, 0x38, 5, 0);
    put(file, PIECE, places, sizeof places);
    put_list(file, 0x48, 5, 0x40);
    for (size_t i = 0; i < 5; i++) {
        uint8_t point[20] = {};
        const uint32_t shares = 8 << 10 | 23 << 5; // of the first layer and of the second
        point[4] = shares & 255;
        point[7] = (uint8_t)(shares >> 8);
        const uint16_t picture[2] = {0x3c00, 0xb800}; // 1 and -0.5
        memcpy(point + 8, picture, sizeof picture);
        put(file, PIECE + 0x40 + i * sizeof point, point, sizeof point);
    }
    static const uint32_t indices[12] = {0, 1, 1, 1, 2, 3, 0, 1, 4, 0, 2, 3};
    put_list(file, 0x58, 12, 0xb0);
    put(file, PIECE + 0xb0, indices, sizeof indices);
    static const uint32_t groups[4][3] = {{4, 0, 2}, {6, 3, 5}, {0, 6, 8}, {2, 9, 11}};
    static const uint8_t materials[4][2] = {{0, 1}, {0, 0}, {0, 1}, {1, 1}};
    put_list(file, 0x78, 4, 0xe0);
    for (size_t i = 0; i < 4; i++) {
        put(file, PIECE + 0xe0 + i * 0x1c, groups[i], sizeof groups[i]);
        put(file, PIECE + 0xe0 + i * 0x1c + 0x14, materials[i], sizeof materials[i]);
    }
    put(file, PIECE + 0xe0 + 4 * 0x1c - 1, "", 1);
}

/// Reads the building from pieces of memory of just their sizes, so that reading past their ends is seen.
///
/// @param size          How much of its file there is.
/// @param outside_size  And of its outside's.
/// @param look          Its look.
/// @param out           Receives the shape.
/// @return What the reader returned.
static bool read(const size_t size, const size_t outside_size, const uint32_t look, WSModModelShape* out) {
    uint8_t* building = malloc(size > 0 ? size : 1);
    uint8_t* outside = malloc(outside_size > 0 ? outside_size : 1);
    memcpy(building, g_building.bytes, size);
    memcpy(outside, g_outside.bytes, outside_size);
    const bool result = wsmod_building_shape_read(building, size, outside, outside_size, look, out);
    free(building);
    free(outside);
    return result;
}

/// Whether two names are the same.
static bool named(const uint16_t* name, const uint16_t* other) {
    size_t i = 0;
    while (name[i] != 0 && name[i] == other[i]) {
        i++;
    }
    return name[i] == other[i];
}

/// The triangles of each material, with their layers' shares and textures, and its size without what is not drawn.
static void test_shape() {
    make_building();
    make_outside();
    WSModModelShape shape;
    CHECK(read(g_building.size, g_outside.size, 0, &shape));
    CHECK(shape.part_count == 2 && shape.index_count == 9);
    CHECK(shape.parts[0].first == 0 && shape.parts[0].count == 6 && shape.parts[1].count == 3);
    CHECK(named(shape.parts[0].layers[0].file, u"Wall") && !shape.parts[0].layers[0].holes);
    CHECK(named(shape.parts[0].layers[1].file, u"Moss") && shape.parts[0].layers[1].holes);
    CHECK(named(shape.parts[1].layers[0].file, u"Roof") && !shape.parts[1].layers[0].holes);
    CHECK(shape.indices[5] == 3 && shape.points[3].picture[0] == 1.0f && shape.points[3].picture[1] == -0.5f);
    CHECK(shape.low == -2.0f && shape.high == 5.0f && shape.wide == 4.0f && shape.max[0] == 3.0f);
    wsmod_model_shape_free(&shape);
}

/// A group of one layer has that alone; one of all has them by its points' shares.
static void test_shares() {
    make_building();
    make_outside();
    const uint32_t none = 0;
    put(&g_outside, PIECE + 0xe0 + 3 * 0x1c, &none, sizeof none); // else the third point is of the second material too
    WSModModelShape shape;
    CHECK(read(g_building.size, g_outside.size, 0, &shape));
    CHECK(shape.points[0].shares[0] == 1.0f && shape.points[0].shares[1] == 0.0f);
    CHECK(fabsf(shape.points[2].shares[0] - 8.0f / 31.0f) < 1e-6f);
    CHECK(fabsf(shape.points[2].shares[1] - 23.0f / 31.0f) < 1e-6f && shape.points[2].color[0] == 0.5f);
    wsmod_model_shape_free(&shape);
}

/// The look by its name's number; one it does not have is the first.
static void test_looks() {
    make_building();
    make_outside();
    WSModModelShape shape;
    CHECK(read(g_building.size, g_outside.size, BLUE, &shape) && named(shape.parts[0].layers[0].file, u"Blue"));
    wsmod_model_shape_free(&shape);
    CHECK(read(g_building.size, g_outside.size, BLUE + 1, &shape) && named(shape.parts[0].layers[0].file, u"Wall"));
    wsmod_model_shape_free(&shape);
}

/// The file of its outside: that of the piece which says so.
static void test_outside() {
    make_building();
    uint16_t name[WSMOD_MODEL_NAME_MAX];
    CHECK(wsmod_building_outside(g_building.bytes, g_building.size, MILL, name));
    CHECK(named(name, u"Art\\Mill.Out.i3"));
    CHECK(!wsmod_building_outside(g_building.bytes, g_building.size, u".i3", name));
    static uint16_t long_name[WSMOD_MODEL_NAME_MAX];
    for (size_t i = 0; i + 1 < WSMOD_MODEL_NAME_MAX; i++) {
        long_name[i] = 'a';
    }
    CHECK(!wsmod_building_outside(g_building.bytes, g_building.size, long_name, name));
    const uint32_t inside = 0;
    put(&g_building, BUILDING + 0x40 + 0x30, &inside, sizeof inside);
    CHECK(!wsmod_building_outside(g_building.bytes, g_building.size, MILL, name));
}

/// The building that is placed with its furniture; what is no such file, or has no such name, is of none.
static void test_furnished() {
    static Made set;
    static uint16_t name[WSMOD_MODEL_NAME_MAX];
    constexpr size_t head = 0x50;
    memset(&set, 0, sizeof set);
    put(&set, 0, "NGND", 4);
    put_list(&set, 0x28, sizeof MILL / sizeof MILL[0], 0x20);
    put(&set, head + 0x20, MILL, sizeof MILL);
    CHECK(wsmod_building_furnished(set.bytes, set.size, name) && named(name, MILL));
    put(&set, 0, "FEDI", 4);
    CHECK(!wsmod_building_furnished(set.bytes, set.size, name));
    put(&set, 0, "NGND", 4);
    for (size_t size = 0; size < set.size; size++) {
        uint8_t* cut = malloc(size > 0 ? size : 1);
        memcpy(cut, set.bytes, size);
        CHECK(!wsmod_building_furnished(cut, size, name));
        free(cut);
    }
    put_list(&set, 0x28, sizeof MILL / sizeof MILL[0] - 1, 0x20); // without its end
    CHECK(!wsmod_building_furnished(set.bytes, set.size, name));
    put_list(&set, 0x28, 0, 0x20);
    CHECK(!wsmod_building_furnished(set.bytes, set.size, name));
    put_list(&set, 0x28, WSMOD_MODEL_NAME_MAX + 1, 0x20);
    put(&set, head + 0x20 + 2 * WSMOD_MODEL_NAME_MAX, u"", sizeof(uint16_t));
    CHECK(!wsmod_building_furnished(set.bytes, set.size, name));
    make_building();
    CHECK(!wsmod_building_furnished(g_building.bytes, g_building.size, name));
}

/// Files that are cut anywhere are not read past their ends, nor are places that are not there.
static void test_broken() {
    make_building();
    make_outside();
    WSModModelShape shape;
    for (size_t size = 0; size < g_building.size; size++) {
        if (read(size, g_outside.size, BLUE, &shape)) {
            wsmod_model_shape_free(&shape);
        }
        uint8_t* cut = malloc(size > 0 ? size : 1);
        memcpy(cut, g_building.bytes, size);
        uint16_t name[WSMOD_MODEL_NAME_MAX];
        (void)wsmod_building_outside(cut, size, MILL, name);
        free(cut);
    }
    for (size_t size = 0; size < g_outside.size; size++) {
        CHECK(!read(g_building.size, size, 0, &shape));
    }
    const uint32_t far = 5;
    put(&g_outside, PIECE + 0xb0, &far, sizeof far); // a point that is not there
    CHECK(!read(g_building.size, g_outside.size, 0, &shape));
    make_outside();
    const uint32_t past[3] = {4, 10, 12}; // the last index is not there
    put(&g_outside, PIECE + 0xe0, past, sizeof past);
    CHECK(!read(g_building.size, g_outside.size, 0, &shape));
    make_outside();
    const uint32_t all[3] = {4, 0, 11}; // two groups with all the indices
    put(&g_outside, PIECE + 0xe0, all, sizeof all);
    put(&g_outside, PIECE + 0xe0 + 0x1c, all, sizeof all);
    CHECK(!read(g_building.size, g_outside.size, 0, &shape));
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_shape();
    test_shares();
    test_looks();
    test_outside();
    test_furnished();
    test_broken();
    return check_report();
}
