// test_model_shape.c - host unit tests of `lod`'s `model_shape`, on a file made up here
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lod/model_shape.h"

#include <stdlib.h>
#include <string.h>

static constexpr size_t HEAD = 0x630;
static uint8_t g_file[8192];
static size_t g_size;

/// Writes into the file.
///
/// @param at    Where.
/// @param data  What.
/// @param size  How much.
static void put(const size_t at, const void* data, const size_t size) {
    CHECK(at + size <= sizeof g_file);
    memcpy(g_file + at, data, size);
    g_size = at + size > g_size ? at + size : g_size;
}

/// Writes a list's count and place.
///
/// @param at     Where.
/// @param count  The count.
/// @param place  The place.
static void put_list(const size_t at, const uint64_t count, const uint64_t place) {
    const uint64_t list[2] = {count, place};
    put(at, list, sizeof list);
}

/// Makes a model: four points, one triangle of the first three and one of the last three in a second part, and a third
/// part that is not drawn.
///
/// @param floats  Its places are floats, not 16 bits.
/// @param colors  Its points have colors and shares.
static void make_file(const bool floats, const bool colors) {
    memset(g_file, 0, sizeof g_file);
    g_size = 0;
    put(0, "LDOM", 4);
    // two textures, then their names
    put_list(0x1c0, 2, 0x10);
    put_list(HEAD + 0x10 + 0x10, 5, 0);
    put_list(HEAD + 0x10 + 0x20 + 0x10, 5, 16);
    put(HEAD + 0x50, u"Bark", 10);
    put(HEAD + 0x60, u"Leaf", 10);
    // two materials: bark alone; leaf over bark, and one that is not there
    put_list(0x1f0, 2, 0x100);
    const size_t materials = HEAD + 0x100;
    put_list(materials + 0x20, 1, 0);
    put_list(materials + 0x30 + 0x20, 3, 0x128);
    const size_t layers = materials + 0x60;
    const int16_t textures[4] = {0, 1, 0, -1};
    const uint32_t holes = 1;
    for (size_t i = 0; i < 4; i++) {
        put(layers + i * 0x128, &textures[i], sizeof textures[i]);
    }
    put(layers + 0x128 + 8, &holes, sizeof holes);
    const uint32_t shine = 5; // the first part's: no holes either
    put(layers + 8, &shine, sizeof shine);
    // the leaf glows where the red of another texture says so, in a color that changes; the bark over it by a half
    constexpr int16_t second = 0;
    constexpr uint32_t from_red = 5;
    constexpr uint32_t keys = 2;
    constexpr uint32_t one = 1;
    constexpr uint64_t colors_at = 0x20;
    constexpr uint64_t half_at = 0x10;
    constexpr float half = 0.5f;
    static const float glow_colors[2][4] = {{2.0f, 0.0f, 0.0f, 1.0f}, {4.0f, 2.0f, 0.0f, 1.0f}};
    const size_t leaf = layers + 0x128;
    const size_t lists = (leaf + 3 * 0x128 + 15) / 16 * 16;
    put(leaf + 0x02, &second, sizeof second);
    put(leaf + 0x10, &from_red, sizeof from_red);
    put(leaf + 0x108, &keys, sizeof keys);
    put(leaf + 0x108 + 0x10, &colors_at, sizeof colors_at);
    put(lists + colors_at, glow_colors, sizeof glow_colors);
    put(leaf + 0x128 + 0x60, &one, sizeof one);
    put(leaf + 0x128 + 0x60 + 0x10, &half_at, sizeof half_at);
    put(lists + half_at, &half, sizeof half);
    // the geometry
    put_list(0x250, 1, 0x800);
    const size_t geometry = HEAD + 0x800;
    const size_t base = geometry + 0xd0;
    const uint32_t points = 4;
    const uint16_t stride = 28;
    const uint8_t kinds[11] = {floats ? 1 : 2, 3, 3, 3, 4, 4, colors ? 4 : 0, colors ? 4 : 0, 5};
    const uint8_t places[11] = {0, 0, 0, 0, 0, 0, 12, 16, 20};
    put(geometry + 0x18, &points, sizeof points);
    put(geometry + 0x1c, &stride, sizeof stride);
    put(geometry + 0x20, kinds, sizeof kinds);
    put(geometry + 0x2b, places, sizeof places);
    static const float at[4][3] = {{-1.0f, -0.5f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 4.0f, 0.0f}, {3.0f, 8.0f, -4.0f}};
    for (size_t i = 0; i < 4; i++) {
        const int16_t shorts[3] = {(int16_t)(at[i][0] * 1024), (int16_t)(at[i][1] * 1024), (int16_t)(at[i][2] * 1024)};
        const uint8_t color[4] = {51, 102, 255, 9};
        const uint8_t shares[4] = {0, 204, 51, 0};
        const uint16_t halves[2] = {0x3c00, 0xb800}; // 1 and -0.5
        put(base + i * stride, floats ? (const void*)at[i] : shorts, floats ? sizeof at[i] : sizeof shorts);
        put(base + i * stride + 12, color, sizeof color);
        put(base + i * stride + 16, shares, sizeof shares);
        put(base + i * stride + 20, halves, sizeof halves);
    }
    const uint32_t indices = 9;
    const uint8_t index_bytes = 2;
    const uint64_t indices_at = 0x80;
    const uint16_t index[9] = {0, 1, 2, 0, 1, 2, 0, 0, 0}; // the second part's from its first point on
    put(geometry + 0x68, &indices, sizeof indices);
    put(geometry + 0x6c, &index_bytes, sizeof index_bytes);
    put(geometry + 0x78, &indices_at, sizeof indices_at);
    put(base + indices_at, index, sizeof index);
    put_list(geometry + 0x80, 3, 0xa0);
    static const uint32_t parts[3][4] = {{0, 0, 3, 3}, {6, 0, 3, 1}, {3, 1, 3, 3}};
    static const uint16_t material[3] = {0, 0, 1};
    static const uint8_t flags[3] = {0, 10, 0};
    for (size_t i = 0; i < 3; i++) {
        const size_t part = base + 0xa0 + i * 0x70;
        put(part, parts[i], sizeof parts[i]);
        put(part + 0x16, &material[i], sizeof material[i]);
        put(part + 0x38, &flags[i], sizeof flags[i]);
        put(part + 0x6f, "", 1);
    }
}

/// Reads the file from a piece of memory of just its size, so that reading past its end is seen.
///
/// @param size   How much of it there is.
/// @param shape  Receives it.
/// @return What reading it gives.
static bool read(const size_t size, WSModModelShape* shape) {
    uint8_t* copy = malloc(size > 0 ? size : 1);
    memcpy(copy, g_file, size);
    const bool result = wsmod_model_shape_read(copy, size, shape);
    free(copy);
    return result;
}

/// Whether two names are the same.
static bool named(const uint16_t* name, const uint16_t* text) {
    return memcmp(name, text, 5 * sizeof *text) == 0;
}

/// Points, triangles, layers, and size, with places of both kinds.
static void test_shape() {
    for (int floats = 0; floats < 2; floats++) {
        make_file(floats, true);
        WSModModelShape shape;
        CHECK(read(g_size, &shape));
        CHECK(shape.point_count == 4 && shape.index_count == 6 && shape.part_count == 2);
        const WSModModelPoint* last = &shape.points[3];
        CHECK(last->place[0] == 3.0f && last->place[1] == 8.0f && last->place[2] == -4.0f);
        CHECK(last->picture[0] == 1.0f && last->picture[1] == -0.5f);
        CHECK(near(last->color[0], 1.0f, 0.001f) && near(last->color[1], 0.4f, 0.001f) &&
            near(last->color[2], 0.2f, 0.001f));
        CHECK(near(last->shares[0], 0.2f, 0.001f) && near(last->shares[1], 0.8f, 0.001f) && last->shares[2] == 0.0f);
        CHECK(shape.parts[1].first == 3 && shape.parts[1].count == 3);
        CHECK(shape.indices[2] == 2 && shape.indices[3] == 1 && shape.indices[5] == 3);
        CHECK(named(shape.parts[0].layers[0].file, u"Bark") && !shape.parts[0].layers[0].holes);
        CHECK(shape.parts[0].layers[1].file[0] == 0);
        CHECK(named(shape.parts[1].layers[0].file, u"Leaf") && shape.parts[1].layers[0].holes);
        CHECK(named(shape.parts[1].layers[1].file, u"Bark") && !shape.parts[1].layers[1].holes);
        CHECK(shape.parts[1].layers[2].file[0] == 0);
        const WSModModelLayer* leaf = &shape.parts[1].layers[0];
        CHECK(leaf->glow_from == WSMOD_GLOW_RED && leaf->glow == 1.0f && named(leaf->glow_file, u"Bark"));
        CHECK(leaf->glow_color[0] == 3.0f && leaf->glow_color[1] == 1.0f && leaf->glow_color[2] == 0.0f);
        CHECK(shape.parts[1].layers[1].glow_from == WSMOD_GLOW_EVEN && shape.parts[1].layers[1].glow == 0.5f &&
            shape.parts[1].layers[1].glow_color[1] == 1.0f);
        CHECK(shape.parts[0].layers[0].glow == 0.0f);
        CHECK(shape.low == -0.5f && shape.high == 8.0f && shape.wide == 5.0f);
        wsmod_model_shape_free(&shape);
    }
}

/// Points without colors leave the texture as it is, and are all of the first layer.
static void test_plain() {
    make_file(false, false);
    WSModModelShape shape;
    CHECK(read(g_size, &shape));
    CHECK(near(shape.points[0].color[1], 0.5f, 0.01f) && shape.points[0].shares[0] == 1.0f &&
        shape.points[0].shares[1] == 0.0f);
    wsmod_model_shape_free(&shape);
}

/// What a point has of a layer that its part does not have goes to those it has; triangles whose points are clear
/// are left out where there are holes.
static void test_shares() {
    make_file(false, true);
    const size_t base = HEAD + 0x800 + 0xd0;
    const uint8_t missing[4] = {204, 0, 51, 0}; // most is of the third layer
    const uint8_t only[4] = {0, 255, 0, 0}; // all is of the second
    put(base + 3 * 28 + 16, missing, sizeof missing);
    put(base + 16, only, sizeof only);
    WSModModelShape shape;
    CHECK(read(g_size, &shape));
    CHECK(near(shape.points[3].shares[0], 1.0f, 0.001f) && shape.points[3].shares[2] == 0.0f);
    CHECK(shape.points[0].shares[0] == 1.0f && shape.points[0].shares[1] == 0.0f);
    wsmod_model_shape_free(&shape);
    const uint8_t clear[4] = {0, 255, 0, 0}; // its color's last number
    for (size_t i = 0; i < 4; i++) {
        put(base + i * 28 + 12, clear, sizeof clear);
    }
    CHECK(read(g_size, &shape)); // the second part has holes, the first is solid
    CHECK(shape.part_count == 2 && shape.parts[0].count == 3 && shape.parts[1].count == 0);
    CHECK(shape.points[0].shares[0] == 1.0f && shape.high == 4.0f);
    wsmod_model_shape_free(&shape);
}

/// A part that is a light or the like is left out; a model of nothing else is none.
static void test_effects() {
    make_file(false, true);
    const uint32_t light = 3;
    put(HEAD + 0x100 + 0x30 + 0x14, &light, sizeof light); // the second part's material
    WSModModelShape shape;
    CHECK(read(g_size, &shape));
    CHECK(shape.part_count == 1 && shape.index_count == 3 && shape.high == 4.0f);
    wsmod_model_shape_free(&shape);
    put(HEAD + 0x100 + 0x14, &light, sizeof light);
    CHECK(!read(g_size, &shape));
    for (uint32_t way = 0; way <= 2; way++) {
        put(HEAD + 0x100 + 0x14, &way, sizeof way);
        CHECK(read(g_size, &shape) && shape.part_count == 1);
        wsmod_model_shape_free(&shape);
    }
}

/// Writes a bone that hangs on another.
///
/// @param bone      Its record.
/// @param hangs_on  The other, or -1.
/// @param track     Which of its tracks turns or sizes it...
/// @param value     ...and where that value is, after the bones.
/// @param place     Where the value of its place is.
static void put_bone(const size_t bone, const int16_t hangs_on, const size_t track, const uint64_t value,
                     const uint64_t place) {
    const float to_it[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    const uint64_t one = 1;
    put(bone + 0x04, &hangs_on, sizeof hangs_on);
    put(bone + 0x10 + track * 0x18, &one, sizeof one);
    put(bone + 0x10 + track * 0x18 + 0x10, &value, sizeof value);
    put(bone + 0x10 + 6 * 0x18, &one, sizeof one);
    put(bone + 0x10 + 6 * 0x18 + 0x10, &place, sizeof place);
    put(bone + 0x110, to_it, sizeof to_it);
    put(bone + 0x150, to_it[1], 16);
}

/// Fastens the model's points to two bones: one turned half around and 10 m to the side, and one on it that is 1 m up
/// and makes everything twice as large, its points stored 1 m from it. The last point hangs on both.
///
/// @param min  The box in the head.
/// @param max  The same.
static void fasten(const float min[3], const float max[3]) {
    make_file(false, false);
    const size_t geometry = HEAD + 0x800;
    const size_t base = geometry + 0xd0;
    const uint8_t bones_in = 12;
    const uint8_t shares_in = 16;
    put(geometry + 0x2b + 4, &bones_in, 1);
    put(geometry + 0x2b + 5, &shares_in, 1);
    static const uint8_t of[4][4] = {{1}, {0}, {1}, {0, 1}}; // by the part's own numbers
    static const uint8_t shares[4][4] = {{255}, {255}, {255}, {100, 100}};
    for (size_t i = 0; i < 4; i++) {
        put(base + i * 28 + bones_in, of[i], sizeof of[i]);
        put(base + i * 28 + shares_in, shares[i], sizeof shares[i]);
    }
    const uint16_t first = 2; // where the third part's bones begin in the table
    put(base + 0xa0 + 2 * 0x70 + 0x10, &first, sizeof first);
    const size_t bones = HEAD + 0xb00;
    put_list(0x180, 2, bones - HEAD);
    put_bone(bones, -1, 5, 0, 0x10);
    put_bone(bones + 0x160, 0, 1, 0x20, 0x30);
    const size_t values = bones + 2 * 0x160;
    const float to_it = 1.0f;
    put(bones + 0x160 + 0x110 + 14 * sizeof to_it, &to_it, sizeof to_it);
    const int16_t half_round[4] = {0, 16383, 0, 0};
    const float aside[3] = {10.0f, 0.0f, 0.0f};
    const uint16_t twice[3] = {0x4000, 0x4000, 0x4000};
    const float up[3] = {0.0f, 1.0f, 0.0f};
    put(values, half_round, sizeof half_round);
    put(values + 0x10, aside, sizeof aside);
    put(values + 0x20, twice, sizeof twice);
    put(values + 0x30, up, sizeof up);
    const uint16_t table[4] = {1, 0, 0, 1};
    put_list(0x1b0, 4, 0xb00 + 0x400);
    put(HEAD + 0xb00 + 0x400, table, sizeof table);
    put(0x410, min, 3 * sizeof *min);
    put(0x420, max, 3 * sizeof *max);
}

/// The points of a model with bones stand where those have them if that fills its box better, and else as they are. One
/// that is far larger than its box either way is refused.
static void test_bones() {
    WSModModelShape shape;
    static const float min[3] = {5.5f, -0.5f, -2.0f};
    static const float max[3] = {11.0f, 12.5f, 5.0f};
    fasten(min, max);
    CHECK(read(g_size, &shape));
    static const float at[4][3] = {{11.0f, -0.5f, 0.0f}, {9.0f, 0.0f, 0.0f}, {10.0f, 9.0f, -2.0f}, {5.5f, 12.5f, 5.0f}};
    for (size_t i = 0; i < 4; i++) {
        for (size_t axis = 0; axis < 3; axis++) {
            CHECK(near(shape.points[i].place[axis], at[i][axis], 0.001f));
        }
    }
    CHECK(near(shape.high, 12.5f, 0.001f));
    wsmod_model_shape_free(&shape);
    static const float as_is[2][3] = {{-1.0f, -0.5f, -4.0f}, {3.0f, 8.0f, 0.0f}};
    fasten(as_is[0], as_is[1]);
    CHECK(read(g_size, &shape) && shape.points[3].place[0] == 3.0f && shape.high == 8.0f);
    wsmod_model_shape_free(&shape);
    static const float neither[2][3] = {{-1.0f, -0.5f, -6.0f}, {3.0f, 9.0f, 0.0f}}; // nearer to as they are
    fasten(neither[0], neither[1]);
    CHECK(read(g_size, &shape) && shape.points[3].place[0] == 3.0f && shape.high == 8.0f);
    wsmod_model_shape_free(&shape);
    static const float small[2][3] = {{0.0f, 0.0f, -1.0f}, {2.0f, 3.0f, 0.0f}};
    fasten(small[0], small[1]);
    CHECK(!read(g_size, &shape));
}

/// A file that is cut anywhere, or has a wrong byte anywhere, is read without reaching outside of it.
///
/// @param bones  Its points are fastened to some.
static void test_broken(const bool bones) {
    static const float box[2][3] = {{5.5f, -0.5f, -2.0f}, {11.0f, 12.5f, 5.0f}};
    make_file(false, true);
    if (bones) {
        fasten(box[0], box[1]);
    }
    const size_t whole = g_size;
    WSModModelShape shape;
    for (size_t size = 0; size < whole; size += 7) {
        if (read(size, &shape)) {
            wsmod_model_shape_free(&shape);
        }
    }
    CHECK(!read(HEAD + 0x800, &shape) && !shape.points && !shape.indices);
    static const uint8_t wrong[] = {0x7f, 0xff, 0x80};
    for (size_t at = 0; at < whole; at++) {
        for (size_t i = 0; i < sizeof wrong; i++) {
            const uint8_t right = g_file[at];
            g_file[at] = wrong[i];
            if (read(whole, &shape)) {
                wsmod_model_shape_free(&shape);
            }
            g_file[at] = right;
        }
    }
    const uint16_t outside = 4;
    put(HEAD + 0x800 + 0xd0 + 0x80, &outside, sizeof outside);
    CHECK(!read(whole, &shape));
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_shape();
    test_plain();
    test_shares();
    test_effects();
    test_bones();
    test_broken(false);
    test_broken(true);
    return check_report();
}
