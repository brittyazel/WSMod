// test_light_balance.c - host unit tests of `lighting`'s `light_balance`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lighting/light_balance.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

/// Whether two lights are the same but for rounding.
///
/// @param a  One.
/// @param b  The other.
/// @return True if so.
static bool same(const float a, const float b) {
    return fabsf(a - b) < 0.0005f;
}

/// Fills a block: an even sky of 0.5, a source in it of 0.8, 0.6 and 0.0 where the sun is, and a sun of 0.25.
///
/// The source is put in as the light max(0, cosine) gives, in the nine numbers the game keeps it in, worked out here
/// from the factors its shaders' constants are made with.
///
/// @param block  Receives it.
static void fill(float block[WSMOD_SUN_BLOCK_FLOATS]) {
    memset(block, 0, WSMOD_SUN_BLOCK_FLOATS * sizeof *block);
    const float x = 0.48f;
    const float y = 0.6f;
    const float z = 0.64f;
    const float sources[3] = {0.8f, 0.6f, 0.0f};
    for (size_t colour = 0; colour < 3; colour++) {
        float* n = &block[colour * 12];
        const float source = sources[colour];
        n[0] = (0.5f + source / 4) / 0.282095f;
        n[1] = -source * y / 2 / 0.325735f;
        n[2] = source * z / 2 / 0.325735f;
        n[3] = -source * x / 2 / 0.325735f;
        n[4] = source * 0.625f * x * y / 0.273137f;
        n[5] = -source * 0.625f * y * z / 0.273137f;
        n[6] = source * 0.46875f * (z * z - 1.0f / 3) / 0.236544f;
        n[7] = -source * 0.625f * z * x / 0.273137f;
        n[8] = source * 0.15625f * (x * x - y * y) / 0.136569f;
        block[0x24 + colour] = 0.25f;
    }
    block[0x2c] = x;
    block[0x2d] = y;
    block[0x2e] = z;
    block[0xad] = 0.1f;
}

/// Makes a scene's sun and sky darker.
///
/// @param block  The scene's block; changed.
/// @param share  How much is left.
static void dim(float block[WSMOD_SUN_BLOCK_FLOATS], const float share) {
    for (size_t i = 0; i < 0x27; i++) {
        block[i] *= share;
    }
}

/// The sky's light as the shaders' formula has it, for a few surfaces: the block's own numbers against the light it was
/// made of.
static void test_sky_light() {
    float block[WSMOD_SUN_BLOCK_FLOATS];
    fill(block);
    static const float normals[][3] = {{0.48f, 0.6f, 0.64f}, {-0.48f, -0.6f, -0.64f}, {0, 1, 0}, {1, 0, 0}, {0, 0, -1}};
    for (size_t i = 0; i < sizeof normals / sizeof normals[0]; i++) {
        const float* n = normals[i];
        const float cosine = n[0] * 0.48f + n[1] * 0.6f + n[2] * 0.64f;
        const float share = 0.25f + 0.5f * cosine + 0.3125f * (cosine * cosine - 1.0f / 3);
        CHECK(same(wsmod_sky_light(block, 0, n), 0.5f + 0.8f * share));
        CHECK(same(wsmod_sky_light(block, 1, n), 0.5f + 0.6f * share));
        CHECK(same(wsmod_sky_light(block, 2, n), 0.5f));
    }
}

/// The whole source taken out leaves the even sky in every direction, and the sun gets what faces it lost, in its
/// colour; the rest of the block stays.
static void test_sun_from_sky() {
    float before[WSMOD_SUN_BLOCK_FLOATS];
    fill(before);
    before[0xc3] = 7.0f;
    before[0x28] = 1.9f;
    float block[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(block, before, sizeof block);
    const WSModLightBalance all = {.sun_from_sky = 1, .sky = 1, .sky_night = 1.0f};
    wsmod_balance_sun(block, &all);
    static const float normals[][3] = {{0.48f, 0.6f, 0.64f}, {-0.48f, -0.6f, -0.64f}, {0, 1, 0}, {1, 0, 0}, {0, 0, -1}};
    for (size_t i = 0; i < sizeof normals / sizeof normals[0]; i++) {
        for (unsigned colour = 0; colour < 3; colour++) {
            CHECK(same(wsmod_sky_light(block, colour, normals[i]), 0.5f));
        }
    }
    const float facing = 0.25f + 0.5f + 0.3125f * 2 / 3;
    CHECK(same(block[0x24], 0.25f + 0.8f * facing * 0.92f / 0.83f));
    CHECK(same(block[0x25], 0.25f + 0.6f * facing * 0.92f / 0.83f));
    CHECK(same(block[0x26], 0.25f));
    CHECK(memcmp(&block[0x28], &before[0x28], (WSMOD_SUN_BLOCK_FLOATS - 0x28) * sizeof *block) == 0);
}

/// Half the source and a dimmer sky: what faces the sun gets as much in all, what faces away gets no more than before.
static void test_shade_gets_darker() {
    float before[WSMOD_SUN_BLOCK_FLOATS];
    fill(before);
    float block[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(block, before, sizeof block);
    const WSModLightBalance half = {.sun_from_sky = 0.5f, .sky = 0.8f, .sky_night = 1.0f};
    wsmod_balance_sun(block, &half);
    const float to_sun[3] = {0.48f, 0.6f, 0.64f};
    const float away[3] = {-0.48f, -0.6f, -0.64f};
    for (unsigned colour = 0; colour < 3; colour++) {
        const float lit_before = 0.92f * wsmod_sky_light(before, colour, to_sun) + 0.83f * before[0x24 + colour];
        const float lit_after = 0.92f * wsmod_sky_light(block, colour, to_sun) + 0.83f * block[0x24 + colour];
        CHECK(same(lit_before, lit_after));
        CHECK(wsmod_sky_light(block, colour, away) < 0.85f * wsmod_sky_light(before, colour, away));
    }
}

/// Left as they are: any block when nothing is asked for, one from indoors, and the shape of a sky that is darker
/// towards the sun.
static void test_left_alone() {
    float before[WSMOD_SUN_BLOCK_FLOATS];
    fill(before);
    float block[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(block, before, sizeof block);
    const WSModLightBalance none = {.sky = 1, .sky_night = 1.0f};
    wsmod_balance_sun(block, &none);
    CHECK(memcmp(block, before, sizeof block) == 0);

    const WSModLightBalance all = {.sun_from_sky = 1, .sky = 0.5f, .sky_night = 1.0f};
    before[0xad] = 1.0f;
    memcpy(block, before, sizeof block);
    wsmod_balance_sun(block, &all);
    CHECK(memcmp(block, before, sizeof block) == 0);

    fill(before);
    for (size_t i = 0x2c; i < 0x2f; i++) {
        before[i] = -before[i];
    }
    memcpy(block, before, sizeof block);
    const WSModLightBalance source_only = {.sun_from_sky = 1, .sky = 1, .sky_night = 1.0f, .moon_saturation = 1};
    wsmod_balance_sun(block, &source_only);
    CHECK(memcmp(block, before, sizeof block) == 0);
}

/// A lamp of each kind: all change their strength, only those that shine from a point their reach, and nothing else
/// changes.
static void test_lamps() {
    for (int32_t kind = 0; kind < 5; kind++) {
        alignas(16) unsigned char before[WSMOD_LAMP_BLOCK_BYTES];
        float numbers[WSMOD_LAMP_BLOCK_BYTES / sizeof(float)];
        for (size_t i = 0; i < sizeof numbers / sizeof numbers[0]; i++) {
            numbers[i] = 1.0f + (float)i;
        }
        memcpy(before, numbers, sizeof before);
        memcpy(before + 0x48, &kind, sizeof kind);
        alignas(16) unsigned char block[WSMOD_LAMP_BLOCK_BYTES];
        memcpy(block, before, sizeof block);
        wsmod_balance_lamp(block, 0.5f, 1.5f);

        const float reach = kind <= 2 ? 1.5f : 1.0f;
        const float strength = numbers[0x4c / 4] * 0.5f;
        const float distances[2] = {numbers[0x98 / 4] * reach, numbers[0x9c / 4] * reach};
        memcpy(before + 0x4c, &strength, sizeof strength);
        memcpy(before + 0x98, distances, sizeof distances);
        CHECK(memcmp(block, before, sizeof block) == 0);
    }
}

/// A lamp made a quarter stronger and to reach further: a dim one gets both, one near full brightness as much as takes
/// it there, and one at or past that stays the game's. Made weaker, the brightest is too.
static void test_bright_lamps() {
    const struct {
        float diffuse; ///< Its strongest colour.
        float ambient;
        float strength; ///< The game's.
        float times; ///< What it comes out as.
    } lamps[] = {
            {0.48f, 0.0f, 1.0f, 1.25f}, {1.0f, 0.0f, 0.5f, 1.25f}, {0.8f, 0.0f, 1.0f, 1.25f},
            {0.9f, 0.0f, 1.0f, 1.0f / 0.9f}, {0.5f, 0.4f, 1.0f, 1.0f / 0.9f}, {1.0f, 0.0f, 1.0f, 1.0f},
            {1.02f, 0.0f, 1.0f, 1.0f}, {0.8f, 0.0f, 2.0f, 1.0f},
        };
    for (size_t i = 0; i < sizeof lamps / sizeof lamps[0]; i++) {
        alignas(16) float block[WSMOD_LAMP_BLOCK_BYTES / sizeof(float)] = {};
        block[0x4c / 4] = lamps[i].strength;
        block[0x50 / 4 + 1] = lamps[i].ambient;
        block[0x60 / 4] = lamps[i].diffuse * 0.5f;
        block[0x60 / 4 + 1] = lamps[i].diffuse;
        block[0x98 / 4] = 6.4f;
        block[0x9c / 4] = 25.6f;
        float weaker[WSMOD_LAMP_BLOCK_BYTES / sizeof(float)];
        memcpy(weaker, block, sizeof weaker);
        wsmod_balance_lamp((unsigned char*)block, 1.25f, 1.15f);
        const float reach = 1.0f + 0.15f * (lamps[i].times - 1.0f) / 0.25f;
        CHECK(same(block[0x4c / 4], lamps[i].strength * lamps[i].times));
        CHECK(same(block[0x98 / 4], 6.4f * reach) && same(block[0x9c / 4], 25.6f * reach));
        wsmod_balance_lamp((unsigned char*)weaker, 0.5f, 1.15f);
        CHECK(same(weaker[0x4c / 4], lamps[i].strength * 0.5f) && same(weaker[0x9c / 4], 25.6f * 1.15f));
    }
}

/// How much of a day it is by the light: none in the dark, all of it in bright light, rising all the way in between;
/// and the same whether or not the sun has been given the sky's light.
static void test_daylight() {
    float last = 0.0f;
    for (int i = 0; i <= 20; i++) {
        float block[WSMOD_SUN_BLOCK_FLOATS] = {};
        for (size_t colour = 0; colour < 3; colour++) {
            block[0x24 + colour] = 0.1f * (float)i; // no sky: the sun alone
        }
        const float day = wsmod_daylight(block);
        CHECK(day >= last && (i > 6 || same(day, 0.0f)) && (i < 14 || same(day, 1.0f)));
        CHECK(i != 10 || same(day, 0.5f));
        last = day;
    }
    float block[WSMOD_SUN_BLOCK_FLOATS];
    fill(block);
    dim(block, 0.6f); // an evening
    const float before = wsmod_daylight(block);
    CHECK(before > 0.1f && before < 0.9f);
    const WSModLightBalance balance = {.sun_from_sky = 0.75f, .sky = 1, .sky_night = 1.0f, .moon_saturation = 1};
    wsmod_balance_sun(block, &balance);
    CHECK(same(wsmod_daylight(block), before));
}

/// At night the sun gets nothing from the sky, and the moonlight loses the share of its colour asked for, not its
/// brightness.
static void test_night() {
    float before[WSMOD_SUN_BLOCK_FLOATS];
    fill(before);
    dim(before, 0.2f);
    before[0x24] = 0.06f;
    before[0x25] = 0.17f;
    before[0x26] = 0.63f;
    CHECK(wsmod_daylight(before) == 0.0f);
    float block[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(block, before, sizeof block);
    const WSModLightBalance as_it_is = {.sun_from_sky = 1, .sky = 1, .sky_night = 1.0f, .moon_saturation = 1};
    wsmod_balance_sun(block, &as_it_is);
    CHECK(memcmp(block, before, sizeof block) == 0);
    const WSModLightBalance half = {.sun_from_sky = 1, .sky = 1, .sky_night = 1.0f, .moon_saturation = 0.5f};
    wsmod_balance_sun(block, &half);
    const float grey = 0.2125f * 0.06f + 0.7154f * 0.17f + 0.0721f * 0.63f;
    CHECK(same(block[0x24], (0.06f + grey) / 2) && same(block[0x25], (0.17f + grey) / 2) &&
        same(block[0x26], (0.63f + grey) / 2));
    CHECK(memcmp(block, before, 0x24 * sizeof *block) == 0);
}

/// As dim a sun that is not blue keeps its colour: orange, golden, green, and white; one a little blue loses a little.
static void test_dim_sun() {
    static const float suns[][3] = {{0.62f, 0.34f, 0.13f}, {0.35f, 0.27f, 0.08f}, {0.12f, 0.21f, 0.03f},
                                    {0.2f, 0.2f, 0.2f}, {0.0f, 0.0f, 0.0f}};
    const WSModLightBalance grey = {.sky = 1, .sky_night = 1.0f, .moon_saturation = 0};
    float block[WSMOD_SUN_BLOCK_FLOATS];
    for (size_t i = 0; i < sizeof suns / sizeof suns[0]; i++) {
        fill(block);
        dim(block, 0.05f);
        memcpy(&block[0x24], suns[i], sizeof suns[i]);
        CHECK(wsmod_daylight(block) < 0.2f);
        wsmod_balance_sun(block, &grey);
        CHECK(memcmp(&block[0x24], suns[i], sizeof suns[i]) == 0);
    }
    fill(block);
    dim(block, 0.05f);
    block[0x24] = 0.17f;
    block[0x25] = 0.17f;
    block[0x26] = 0.2f; // 15% bluer: half a moon
    const float luminance = 0.17f + 0.0721f * 0.03f;
    wsmod_balance_sun(block, &grey);
    CHECK(same(block[0x26], (0.2f + luminance) / 2));
}

/// The haze goes by the view distance, but one that is further off, or that is to stay the game's, does not change, nor
/// does anything else; a scene without haze gets none, and one indoors keeps its own; a place's own
/// fog stays, and what is between a fog and the ordinary haze goes a part of the way.
static void test_fog() {
    static const struct {
        bool to_view;
        float lift; ///< 1: indoors.
        float view;
        float game_start;
        float game_end;
        float start;
        float end;
    } cases[] = {{true, 0, 600, 50, 700, 1200, 2400}, {true, 0, 100, 50, 700, 50, 700}, {true, 0, 0, 50, 700, 50, 700},
                 {false, 0, 600, 50, 700, 50, 700}, {true, 0, 600, 50, 0, 50, 0}, {true, 1, 600, 50, 700, 50, 700},
                 {true, 0, 600, 0, 55, 0, 55}, {true, 0, 600, 0, 500, 0, 500}, {true, 0, 600, 0, 600, 600, 1500}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        float before[WSMOD_SUN_BLOCK_FLOATS];
        for (size_t k = 0; k < WSMOD_SUN_BLOCK_FLOATS; k++) {
            before[k] = 1.0f + (float)k;
        }
        before[0x2b8 / 4] = cases[i].game_start;
        before[0x2bc / 4] = cases[i].game_end;
        before[0x2f0 / 4] = cases[i].view;
        before[0xad] = cases[i].lift;
        float block[WSMOD_SUN_BLOCK_FLOATS];
        memcpy(block, before, sizeof block);
        const WSModLightBalance balance = {.fog_to_view = cases[i].to_view};
        wsmod_balance_fog(block, &balance);
        CHECK(same(block[0x2b8 / 4], cases[i].start) && same(block[0x2bc / 4], cases[i].end));
        block[0x2b8 / 4] = cases[i].game_start;
        block[0x2bc / 4] = cases[i].game_end;
        CHECK(memcmp(block, before, sizeof block) == 0);
    }
}

/// The haze over the sky hides by day at least as much as asked for, a thicker one of the game's stays, nothing is
/// added at night, and nothing else changes.
static void test_sky_haze() {
    const WSModLightBalance balance = {.sky_haze = 0.3f};
    static const struct {
        float light;
        float haze;
        float after;
    } cases[] = {{1.0f, 0.0f, 0.3f}, {1.0f, 0.8f, 0.8f}, {0.2f, 0.0f, 0.0f}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        float before[WSMOD_SUN_BLOCK_FLOATS];
        fill(before);
        dim(before, cases[i].light);
        before[0x2e4 / 4] = cases[i].haze;
        float block[WSMOD_SUN_BLOCK_FLOATS];
        memcpy(block, before, sizeof block);
        wsmod_balance_sky_haze(block, &balance);
        CHECK(same(block[0x2e4 / 4], cases[i].after));
        block[0x2e4 / 4] = cases[i].haze;
        CHECK(memcmp(block, before, sizeof block) == 0);
    }
}

/// A room's own light loses the same share of everything, less by day than at night; the way to its light, its
/// haze and the rest stay.
static void test_room() {
    float room[WSMOD_SUN_BLOCK_FLOATS];
    for (size_t i = 0; i < WSMOD_SUN_BLOCK_FLOATS; i++) {
        room[i] = 1.0f + (float)i;
    }
    const WSModLightBalance balance = {.room_night = 0.7f, .room_day = 0.9f};
    float block[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(block, room, sizeof block);
    wsmod_balance_room(block, &balance, 1.0f);
    CHECK(same(block[0], 0.9f * room[0]) && same(block[0x24], 0.9f * room[0x24]) && same(block[0x2c], room[0x2c]));
    memcpy(block, room, sizeof block);
    wsmod_balance_room(block, &balance, 0.0f);
    for (size_t i = 0; i < WSMOD_SUN_BLOCK_FLOATS; i++) {
        const bool of_the_sky = i < 0x24 && i % 0x0c < 9;
        const bool of_the_light = (i >= 0x24 && i < 0x27) || (i >= 0x28 && i < 0x2b);
        CHECK(same(block[i], of_the_sky || of_the_light ? 0.7f * room[i] : room[i]));
    }
    memcpy(block, room, sizeof block);
    wsmod_balance_room(block, &balance, 0.5f);
    CHECK(same(block[0x24], 0.8f * room[0x24]));
}

/// At night half of the sky's own light goes, and the moon's stays as it was; by day nothing changes, and between them
/// some.
static void test_dark_night() {
    static const float up[3] = {0.0f, 1.0f, 0.0f};
    const WSModLightBalance all = {.moon_saturation = 1.0f, .sky = 1.0f, .sky_night = 1.0f};
    const WSModLightBalance half = {.moon_saturation = 1.0f, .sky = 1.0f, .sky_night = 0.5f};
    static const float strengths[3] = {0.2f, 0.7f, 3.0f}; // of the sky: night, dusk and day
    for (size_t i = 0; i < 3; i++) {
        float before[WSMOD_SUN_BLOCK_FLOATS] = {};
        for (size_t colour = 0; colour < 3; colour++) {
            before[colour * 12] = strengths[i] / 0.282095f; // even
            before[0x24 + colour] = 0.25f;
        }
        before[0x2d] = 1.0f; // from straight above
        const float day = wsmod_daylight(before);
        CHECK(i == 0 ? day == 0.0f : i == 1 ? day > 0.2f && day < 0.9f : day == 1.0f);
        float with_all[WSMOD_SUN_BLOCK_FLOATS];
        float with_half[WSMOD_SUN_BLOCK_FLOATS];
        memcpy(with_all, before, sizeof before);
        memcpy(with_half, before, sizeof before);
        wsmod_balance_sun(with_all, &all);
        wsmod_balance_sun(with_half, &half);
        for (unsigned colour = 0; colour < 3; colour++) {
            const float kept = wsmod_sky_light(with_half, colour, up) / wsmod_sky_light(with_all, colour, up);
            CHECK(fabsf(kept - (0.5f + 0.5f * day)) < 0.001f);
            CHECK(same(with_half[0x24 + colour], with_all[0x24 + colour]));
        }
        // with hardly any asked for there is a floor
        const WSModLightBalance little = {.moon_saturation = 1.0f, .sky = 1.0f, .sky_night = 0.14f};
        wsmod_balance_sun(before, &little);
        const float kept = wsmod_sky_light(before, 0, up) / wsmod_sky_light(with_all, 0, up);
        CHECK(fabsf(kept - fmaxf(0.14f + 0.86f * day, 0.43f)) < 0.001f);
    }
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_sky_light();
    test_sun_from_sky();
    test_shade_gets_darker();
    test_left_alone();
    test_lamps();
    test_bright_lamps();
    test_daylight();
    test_night();
    test_dim_sun();
    test_fog();
    test_sky_haze();
    test_room();
    test_dark_night();
    return check_report();
}
