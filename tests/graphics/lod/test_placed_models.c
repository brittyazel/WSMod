// test_placed_models.c - host unit tests of `lod`'s `placed_models`, on a file made up here
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lod/placed_models.h"

#include <stdlib.h>
#include <string.h>

static uint8_t g_file[4096];
static size_t g_size;
static size_t g_count; ///< Where the count of the things is.
static size_t g_found;
static WSModModelPlace g_last;

/// Counts a model.
static void found([[maybe_unused]] void* context, const uint16_t* file, const WSModModelPlace* place) {
    CHECK(context == &g_found && file[0] == 'A');
    g_found++;
    g_last = *place;
    CHECK(place->type && place->type->folder);
}

/// Makes a file of two parts, the second with some things that all have one name.
///
/// @param name    The name.
/// @param places  Where each stands.
/// @param count   How many.
static void make_file(const uint16_t* name, const float places[][3], const uint32_t count) {
    memset(g_file, 0, sizeof g_file);
    memcpy(g_file, "aera", 4);
    memcpy(g_file + 8, "KNHC", 4);
    const uint32_t ground = 12;
    memcpy(g_file + 12, &ground, sizeof ground);
    uint8_t* part = g_file + 16 + ground;
    memcpy(part, "pORP", 4);
    part += 8;
    g_count = (size_t)(part - g_file);
    memcpy(part, &count, sizeof count);
    const uint32_t name_at = 4 + 104 * count;
    for (uint32_t i = 0; i < count; i++) {
        uint8_t* record = part + 4 + 104 * i;
        const float numbers[5] = {1.5f, 0.0f, 0.6f, 0.0f, 0.8f}; // its scale and how it is turned
        const uint8_t tint[4] = {51, 102, 255, 255};
        memcpy(record + 0x14, &name_at, sizeof name_at);
        memcpy(record + 0x1c, numbers, sizeof numbers);
        memcpy(record + 0x30, places[i], 3 * sizeof(float));
        memcpy(record + 0x50, tint, sizeof tint);
    }
    size_t length = 0;
    while (name[length] != 0) {
        length++;
    }
    memcpy(part + name_at, name, (length + 1) * sizeof *name);
    const uint32_t size = name_at + (uint32_t)((length + 1) * sizeof *name);
    memcpy(part - 4, &size, sizeof size);
    g_size = g_count + size;
}

/// Reads a piece of the file, from memory of just its size.
///
/// @param size  How much of it there is.
/// @return How many models were found.
static size_t read(const size_t size) {
    static const WSModSquare square = {.column = 65, .row = 63};
    uint8_t* copy = malloc(size > 0 ? size : 1);
    memcpy(copy, g_file, size);
    g_found = 0;
    wsmod_placed_models_read(copy, size, square, found, &g_found);
    free(copy);
    return g_found;
}

static const uint16_t PINE[] = u"Art\\Prop\\Natural\\Tree\\PointyPine\\Tree_001.m3";

/// Those whose place is in the square, whatever else is in its file.
static void test_places() {
    static const float places[][3] = {{600.0f, 5.0f, -100.0f}, {511.0f, 5.0f, -100.0f}, {600.0f, 5.0f, 1.0f}};
    make_file(PINE, places, 3);
    CHECK(read(g_size) == 1);
    CHECK(g_last.at[0] == 600.0f && g_last.at[1] == 5.0f && g_last.at[2] == -100.0f);
    CHECK(g_last.scale == 1.5f && g_last.turn[1] == 0.6f && g_last.turn[3] == 0.8f);
    CHECK(g_last.tint[0] == 1.0f && near(g_last.tint[1], 0.4f, 0.001f) && near(g_last.tint[2], 0.2f, 0.001f));
}

/// Only models in the folder of a type, and no pieces of trees.
static void test_names() {
    static const float places[][3] = {{600.0f, 5.0f, -100.0f}};
    make_file(u"Art\\Prop\\Natural\\TREE\\POINTYPINE\\TREE.M3", places, 1);
    CHECK(read(g_size) == 1);
    make_file(u"Art\\Prop\\Unnatural\\Water\\PointyPine\\Tree.m3", places, 1);
    CHECK(read(g_size) == 0);
    make_file(u"Art\\Prop\\Natural\\Strain\\Jawbone.m3", places, 1);
    CHECK(read(g_size) == 1 && g_last.type->solid && g_last.type->no_pictures && g_last.type->least_pixels > 0.0f);
    make_file(u"Art\\Prop\\Natural\\Cobwebs\\Cobweb.m3", places, 1);
    CHECK(read(g_size) == 0);
    make_file(u"Art\\Prop\\Natural\\Tree\\PointyPine\\TreeParts_001.m3", places, 1);
    CHECK(read(g_size) == 0);
    make_file(u"Art\\Prop\\Natural\\Tree\\PointyPine\\Tree_001.dgn", places, 1);
    CHECK(read(g_size) == 0);
    make_file(u"Art\\Prop\\Natural\\Rock\\Round\\RockParts_001.m3", places, 1);
    CHECK(read(g_size) == 1 && g_last.type->solid);
    static const uint16_t* const low[] = {
            u"Art\\Prop\\Natural\\Plant\\Corn\\Corn_000.m3", u"Art\\Prop\\Natural\\Bush\\Bush_000.m3",
            u"Art\\Prop\\Natural\\Overgrowth\\Moss_000.m3",
        };
    for (size_t i = 0; i < sizeof low / sizeof low[0]; i++) {
        make_file(low[i], places, 1);
        CHECK(read(g_size) == 1 && !g_last.type->solid);
    }
    static const uint16_t* const detailed[] = {
            u"Art\\Structure\\Model\\Fort\\Gate.i3", u"Art\\Prop\\Natural\\Tree\\House.I3",
            u"Art\\Prop\\Constructed\\Windmill\\Blades.m3",
        };
    for (size_t i = 0; i < sizeof detailed / sizeof detailed[0]; i++) {
        make_file(detailed[i], places, 1);
        CHECK(read(g_size) == 1 && g_last.type->solid && g_last.type->detailed);
    }
    make_file(u"Art\\Structure\\Model\\House_Furnished.dgn", places, 1);
    CHECK(read(g_size) == 1 && g_last.type->solid && g_last.type->detailed);
    make_file(u"Art\\Structure\\Model\\Fort\\Stairs.m3", places, 1);
    CHECK(read(g_size) == 1 && g_last.type->solid && !g_last.type->detailed);
    CHECK(g_last.type->least_pixels == 0.0f);
    make_file(u"Art\\Prop\\Constructed\\Sign\\Mine.m3", places, 1);
    CHECK(read(g_size) == 1 && g_last.type->solid && !g_last.type->detailed && g_last.type->least_pixels > 0.0f);
    make_file(u"Art\\Prop\\Constructed\\Ward\\Air_Effects.m3", places, 1);
    CHECK(read(g_size) == 0);
    make_file(u"Art\\Prop\\Housing\\Sign.m3", places, 1);
    CHECK(read(g_size) == 0);
}

/// What is changed of a building says which look it has.
static void test_look() {
    static const float places[][3] = {{600.0f, 5.0f, -100.0f}};
    make_file(u"Art\\Structure\\Mill.i3", places, 1);
    CHECK(read(g_size) == 1 && g_last.look == 0);
    uint32_t changes[7] = {2, 3, 2, 77, 2, 0, 0x620f2fee}; // two: of a colour, whatever that is of, and of the look
    const uint32_t at = (uint32_t)(g_size - g_count + 3) / 4 * 4;
    memcpy(g_file + g_count + 4 + 0x18, &at, sizeof at);
    memcpy(g_file + g_count + at, changes, sizeof changes);
    const uint32_t size = at + sizeof changes;
    memcpy(g_file + g_count - 4, &size, sizeof size);
    g_size = g_count + size;
    CHECK(read(g_size) == 1 && g_last.look == 0x620f2fee);
    changes[4] = 4;
    memcpy(g_file + g_count + at, changes, sizeof changes);
    CHECK(read(g_size) == 1 && g_last.look == 0);
    changes[4] = 2;
    changes[0] = 1; // the second does not count
    memcpy(g_file + g_count + at, changes, sizeof changes);
    CHECK(read(g_size) == 1 && g_last.look == 0);
    changes[0] = 1000; // more than there are: read as far as they go
    memcpy(g_file + g_count + at, changes, sizeof changes);
    CHECK(read(g_size) == 1 && g_last.look == 0x620f2fee);
    for (uint32_t place = at; place < size + 8; place++) {
        memcpy(g_file + g_count + 4 + 0x18, &place, sizeof place);
        CHECK(read(g_size) == 1);
    }
}

/// Places that are none are left out, and a cut or wrong file is not read past its end.
static void test_broken() {
    static const float places[][3] = {{600.0f, 1e9f, -100.0f}, {600.0f, 5.0f, -100.0f}};
    make_file(PINE, places, 2);
    CHECK(read(g_size) == 1);
    for (size_t size = 0; size < g_size; size++) {
        CHECK(read(size) == 0);
    }
    const uint32_t many = 1000000;
    memcpy(g_file + g_count, &many, sizeof many);
    CHECK(read(g_size) == 1);
    make_file(PINE, places, 2);
    const uint32_t outside = 1u << 31;
    memcpy(g_file + g_count + 4 + 104 + 0x14, &outside, sizeof outside);
    CHECK(read(g_size) == 0);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_places();
    test_names();
    test_look();
    test_broken();
    return check_report();
}
