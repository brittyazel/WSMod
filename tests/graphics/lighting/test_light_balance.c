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
/// @param first   One.
/// @param second  The other.
/// @return True if so.
static bool same(const float first, const float second) {
    return fabsf(first - second) < 0.0005f;
}

/// Fills a block: an even sky of 0.5, a source in it of 0.8, 0.6, and 0.0 where the sun is, and a sun of 0.25.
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
    for (size_t color = 0; color < 3; color++) {
        float* numbers = &block[color * 12];
        const float source = sources[color];
        numbers[0] = (0.5f + source / 4) / 0.282095f;
        numbers[1] = -source * y / 2 / 0.325735f;
        numbers[2] = source * z / 2 / 0.325735f;
        numbers[3] = -source * x / 2 / 0.325735f;
        numbers[4] = source * 0.625f * x * y / 0.273137f;
        numbers[5] = -source * 0.625f * y * z / 0.273137f;
        numbers[6] = source * 0.46875f * (z * z - 1.0f / 3) / 0.236544f;
        numbers[7] = -source * 0.625f * z * x / 0.273137f;
        numbers[8] = source * 0.15625f * (x * x - y * y) / 0.136569f;
        block[0x24 + color] = 0.25f;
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
        const float* normal = normals[i];
        const float cosine = normal[0] * 0.48f + normal[1] * 0.6f + normal[2] * 0.64f;
        const float share = 0.25f + 0.5f * cosine + 0.3125f * (cosine * cosine - 1.0f / 3);
        CHECK(same(wsmod_sky_light(block, 0, normal), 0.5f + 0.8f * share));
        CHECK(same(wsmod_sky_light(block, 1, normal), 0.5f + 0.6f * share));
        CHECK(same(wsmod_sky_light(block, 2, normal), 0.5f));
    }
}

/// The whole source taken out leaves the even sky in every direction, and the sun gets what faces it lost, in its
/// color; the rest of the block stays.
static void test_sun_from_sky() {
    float before[WSMOD_SUN_BLOCK_FLOATS];
    fill(before);
    before[0xc3] = 7.0f;
    before[0x28] = 1.9f;
    float block[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(block, before, sizeof block);
    const WSModLightBalance all = {.sun_from_sky = 1};
    wsmod_balance_sun(block, &all, wsmod_daylight(block), 1.0f - wsmod_daylight(block), nullptr);
    static const float normals[][3] = {{0.48f, 0.6f, 0.64f}, {-0.48f, -0.6f, -0.64f}, {0, 1, 0}, {1, 0, 0}, {0, 0, -1}};
    for (size_t i = 0; i < sizeof normals / sizeof normals[0]; i++) {
        for (unsigned color = 0; color < 3; color++) {
            CHECK(same(wsmod_sky_light(block, color, normals[i]), 0.5f));
        }
    }
    const float facing = 0.25f + 0.5f + 0.3125f * 2 / 3;
    CHECK(same(block[0x24], 0.25f + 0.8f * facing * 0.92f / 0.83f));
    CHECK(same(block[0x25], 0.25f + 0.6f * facing * 0.92f / 0.83f));
    CHECK(same(block[0x26], 0.25f));
    CHECK(memcmp(&block[0x28], &before[0x28], (WSMOD_SUN_BLOCK_FLOATS - 0x28) * sizeof *block) == 0);
}

/// A sun that was moved: the source is taken from where the game had it, as if it stood there still, and the sun gets
/// as much less as it was made weaker. The way to the sun stays the moved one.
static void test_moved_sun() {
    float there[WSMOD_SUN_BLOCK_FLOATS];
    fill(there);
    float block[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(block, there, sizeof block);
    const float moved[3] = {-0.8f, 0.6f, 0.0f};
    memcpy(&block[0x2c], moved, sizeof moved);
    const WSModLightBalance half = {.sun_from_sky = 0.5f};
    const WSModGamesSun games = {.to_sun = {0.48f, 0.6f, 0.64f}, .strength = 0.4f};
    wsmod_balance_sun(there, &half, 1.0f, 0.0f, nullptr);
    wsmod_balance_sun(block, &half, 1.0f, 0.0f, &games);
    CHECK(memcmp(block, there, 0x24 * sizeof *block) == 0);
    for (size_t color = 0; color < 3; color++) {
        CHECK(same(block[0x24 + color] - 0.25f, 0.4f * (there[0x24 + color] - 0.25f)));
    }
    CHECK(there[0x24] > 0.5f && memcmp(&block[0x2c], moved, sizeof moved) == 0);
}

/// Half the source: what faces the sun gets as much in all, what faces away about as much as before, and what the sun only
/// grazes less.
static void test_shade_gets_darker() {
    float before[WSMOD_SUN_BLOCK_FLOATS];
    fill(before);
    float block[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(block, before, sizeof block);
    const WSModLightBalance half = {.sun_from_sky = 0.5f};
    wsmod_balance_sun(block, &half, wsmod_daylight(block), 1.0f - wsmod_daylight(block), nullptr);
    const float to_sun[3] = {0.48f, 0.6f, 0.64f};
    const float away[3] = {-0.48f, -0.6f, -0.64f};
    const float across[3] = {0.0f, 0.729537f, -0.683941f};
    for (unsigned color = 0; color < 3; color++) {
        const float lit_before = 0.92f * wsmod_sky_light(before, color, to_sun) + 0.83f * before[0x24 + color];
        const float lit_after = 0.92f * wsmod_sky_light(block, color, to_sun) + 0.83f * block[0x24 + color];
        CHECK(same(lit_before, lit_after));
        CHECK(wsmod_sky_light(block, color, away) < 1.05f * wsmod_sky_light(before, color, away));
        // the last color's sky has nothing from the sun's side to give
        const float across_before = wsmod_sky_light(before, color, across);
        CHECK(wsmod_sky_light(block, color, across) < (color < 2 ? 0.95f : 1.001f) * across_before);
    }
}

/// Left as they are: any block when nothing is asked for, one from indoors, and the shape of a sky that is darker
/// toward the sun.
static void test_left_alone() {
    float before[WSMOD_SUN_BLOCK_FLOATS];
    fill(before);
    float block[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(block, before, sizeof block);
    const WSModLightBalance none = {};
    wsmod_balance_sun(block, &none, wsmod_daylight(block), 1.0f - wsmod_daylight(block), nullptr);
    CHECK(memcmp(block, before, sizeof block) == 0);

    const WSModLightBalance all = {.sun_from_sky = 1};
    before[0xad] = 1.0f;
    memcpy(block, before, sizeof block);
    wsmod_balance_sun(block, &all, wsmod_daylight(block), 1.0f - wsmod_daylight(block), nullptr);
    CHECK(memcmp(block, before, sizeof block) == 0);

    fill(before);
    for (size_t i = 0x2c; i < 0x2f; i++) {
        before[i] = -before[i];
    }
    memcpy(block, before, sizeof block);
    const WSModLightBalance source_only = {.sun_from_sky = 1, .moon_saturation = 1};
    wsmod_balance_sun(block, &source_only, 1.0f, 0.0f, nullptr);
    CHECK(memcmp(block, before, sizeof block) == 0);
}

/// Lamps' settings.
static const WSModLightBalance LAMPS = {
        .ground_most = 1.3f, .lamp_most = 1.25f, .lamp_least = 0.25f, .lamp_reach = 1.5f,
    };

/// A lamp of each kind: all change their strength, only those that shine from a point their reach, and nothing else
/// changes.
static void test_lamps() {
    for (int32_t kind = 0; kind < 5; kind++) {
        alignas(16) unsigned char before[WSMOD_LAMP_BLOCK_BYTES];
        float numbers[WSMOD_LAMP_BLOCK_BYTES / sizeof(float)];
        for (size_t i = 0; i < sizeof numbers / sizeof numbers[0]; i++) {
            numbers[i] = 1.0f + (float)i; // so bright that only the least is left
        }
        memcpy(before, numbers, sizeof before);
        memcpy(before + 0x48, &kind, sizeof kind);
        alignas(16) unsigned char block[WSMOD_LAMP_BLOCK_BYTES];
        memcpy(block, before, sizeof block);
        const WSModGroundLight dark = {};
        wsmod_balance_lamp(block, &LAMPS, &dark);

        const float reach = kind <= 2 ? 1.5f : 1.0f;
        const float strength = numbers[0x4c / 4] * 0.25f;
        const float distances[2] = {numbers[0x98 / 4] * reach, numbers[0x9c / 4] * reach};
        memcpy(before + 0x4c, &strength, sizeof strength);
        memcpy(before + 0x98, distances, sizeof distances);
        CHECK(memcmp(block, before, sizeof block) == 0);
    }
}

/// A lamp is as strong as the ground can take, in the color that is nearest to the most, up to a limit in the dark and
/// down to one on ground that is bright without it. Its own strength and both of its colors count.
static void test_lamp_strength() {
    const struct {
        float ground; ///< Its light in the lamp's strongest color.
        float other; ///< And in another, where the lamp has half as much.
        float diffuse;
        float ambient;
        float strength; ///< The game's.
        float times; ///< What it comes out as.
    } lamps[] = {
            {0.33f, 0.0f, 0.8f, 0.0f, 1.0f, 0.97f / 0.8f}, // Celestion at midnight, ...
            {0.85f, 0.0f, 0.8f, 0.0f, 1.0f, 0.45f / 0.8f}, // ... at noon,
            {0.33f, 0.0f, 1.02f, 0.0f, 1.0f, 0.97f / 1.02f}, // and its lamp that is brighter than others
            {0.0f, 0.0f, 0.5f, 0.0f, 1.0f, 1.25f}, {1.2f, 0.0f, 0.8f, 0.0f, 1.0f, 0.25f},
            {2.4f, 0.0f, 0.8f, 0.0f, 1.0f, 0.25f},
            {0.5f, 0.0f, 0.5f, 0.3f, 1.0f, 1.0f}, {0.5f, 0.0f, 0.4f, 0.0f, 2.0f, 1.0f},
            {0.0f, 1.0f, 0.8f, 0.0f, 1.0f, 0.3f / 0.4f},
        };
    for (size_t i = 0; i < sizeof lamps / sizeof lamps[0]; i++) {
        alignas(16) float block[WSMOD_LAMP_BLOCK_BYTES / sizeof(float)] = {};
        block[0x4c / 4] = lamps[i].strength;
        block[0x50 / 4 + 1] = lamps[i].ambient;
        block[0x60 / 4] = lamps[i].diffuse * 0.5f;
        block[0x60 / 4 + 1] = lamps[i].diffuse;
        block[0x98 / 4] = 6.4f;
        const WSModGroundLight ground = {.open = {lamps[i].other, lamps[i].ground, 9.0f}}; // it has no blue
        wsmod_balance_lamp((unsigned char*)block, &LAMPS, &ground);
        CHECK(same(block[0x4c / 4], lamps[i].strength * lamps[i].times) && same(block[0x98 / 4], 6.4f * 1.5f));
    }
}

/// The light on level ground: the sky's from above and the sun's by its height, wherever the camera looks; none from a
/// sun below it.
static void test_ground() {
    static const float ups[2][3] = {{0.0f, 1.0f, 0.0f}, {0.0f, 0.6f, 0.8f}};
    for (size_t i = 0; i < 2; i++) {
        float block[WSMOD_SUN_BLOCK_FLOATS] = {};
        for (size_t color = 0; color < 3; color++) {
            block[color * 12] = 0.4f / 0.282095f; // even
            block[0x24 + color] = 0.1f * (float)(color + 1);
        }
        for (size_t axis = 0; axis < 3; axis++) {
            block[0x2c + axis] = ups[i][axis] * 0.6f; // and the rest of its length to the side
        }
        block[0x2c] = 0.8f;
        WSModGroundLight light = wsmod_ground_light(block, ups[i]);
        CHECK(same(light.shade[1], 0.4f * 0.92f) && same(light.open[1], 0.4f * 0.92f + 0.2f * 0.6f * 0.83f));
        CHECK(same(light.open[2], 0.4f * 0.92f + 0.3f * 0.6f * 0.83f));
        for (size_t axis = 1; axis < 3; axis++) {
            block[0x2c + axis] = -block[0x2c + axis];
        }
        light = wsmod_ground_light(block, ups[i]);
        CHECK(same(light.open[1], light.shade[1]));
    }
}

/// How much of a day it is by the light: none in the dark, all of it in bright light, rising all the way in between;
/// and the same whether or not the sun has been given the sky's light.
static void test_daylight() {
    float last = 0.0f;
    for (int i = 0; i <= 20; i++) {
        float block[WSMOD_SUN_BLOCK_FLOATS] = {};
        for (size_t color = 0; color < 3; color++) {
            block[0x24 + color] = 0.1f * (float)i; // no sky: the sun alone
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
    const WSModLightBalance balance = {.sun_from_sky = 0.75f, .moon_saturation = 1};
    wsmod_balance_sun(block, &balance, 1.0f, 0.0f, nullptr); // at dusk the sky is dimmed too
    CHECK(same(wsmod_daylight(block), before));
}

/// At night the sun gets nothing from the sky, and the moonlight loses the share of its color asked for, not its
/// brightness.
static void test_night() {
    float before[WSMOD_SUN_BLOCK_FLOATS];
    fill(before);
    dim(before, 0.2f);
    before[0x24] = 0.06f;
    before[0x25] = 0.17f;
    before[0x26] = 0.63f;
    before[0x28] = 0.4f; // its highlights, less blue
    before[0x29] = 0.42f;
    before[0x2a] = 0.48f;
    CHECK(wsmod_daylight(before) == 0.0f);
    float block[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(block, before, sizeof block);
    const WSModLightBalance as_it_is = {.sun_from_sky = 1, .moon_saturation = 1};
    wsmod_balance_sun(block, &as_it_is, wsmod_daylight(block), 1.0f - wsmod_daylight(block), nullptr);
    CHECK(memcmp(block, before, sizeof block) == 0);
    const WSModLightBalance half = {.sun_from_sky = 1, .moon_saturation = 0.5f};
    wsmod_balance_sun(block, &half, wsmod_daylight(block), 1.0f - wsmod_daylight(block), nullptr);
    const float gray = 0.2125f * 0.06f + 0.7154f * 0.17f + 0.0721f * 0.63f;
    CHECK(same(block[0x24], (0.06f + gray) / 2) && same(block[0x25], (0.17f + gray) / 2) &&
        same(block[0x26], (0.63f + gray) / 2));
    const float highlight_gray = 0.2125f * 0.4f + 0.7154f * 0.42f + 0.0721f * 0.48f; // they lose the same share
    CHECK(same(block[0x28], (0.4f + highlight_gray) / 2) && same(block[0x29], (0.42f + highlight_gray) / 2) &&
        same(block[0x2a], (0.48f + highlight_gray) / 2));
    CHECK(memcmp(block, before, 0x24 * sizeof *block) == 0);
}

/// The same light in a place that is always dark, which has no night, is left as it is.
static void test_always_dark() {
    float before[WSMOD_SUN_BLOCK_FLOATS];
    fill(before);
    dim(before, 0.4f);
    before[0x24] = 0.06f;
    before[0x26] = 0.3f; // blue as a moon
    const WSModLightBalance gray = {.sun_from_sky = 1, .moon_saturation = 0};
    float block[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(block, before, sizeof block);
    CHECK(wsmod_daylight(before) == 0.0f);
    wsmod_balance_sun(block, &gray, 0.0f, 0.0f, nullptr);
    CHECK(memcmp(block, before, sizeof block) == 0);
    wsmod_balance_sun(block, &gray, 0.0f, 1.0f, nullptr);
    CHECK(block[0] < 0.9f * before[0] && block[0x26] < 0.2f);
}

/// As dim a sun that is not blue keeps its color: orange, golden, green, and white; one a little blue loses a little.
static void test_dim_sun() {
    static const float suns[][3] = {
            {0.62f, 0.34f, 0.13f}, {0.35f, 0.27f, 0.08f}, {0.12f, 0.21f, 0.03f},
            {0.2f, 0.2f, 0.2f}, {0.0f, 0.0f, 0.0f}
        };
    const WSModLightBalance gray = {.moon_saturation = 0};
    float block[WSMOD_SUN_BLOCK_FLOATS];
    for (size_t i = 0; i < sizeof suns / sizeof suns[0]; i++) {
        fill(block);
        dim(block, 0.05f);
        memcpy(&block[0x24], suns[i], sizeof suns[i]);
        CHECK(wsmod_daylight(block) < 0.2f);
        wsmod_balance_sun(block, &gray, wsmod_daylight(block), 1.0f - wsmod_daylight(block), nullptr);
        CHECK(memcmp(&block[0x24], suns[i], sizeof suns[i]) == 0);
    }
    fill(block);
    dim(block, 0.05f);
    block[0x24] = 0.17f;
    block[0x25] = 0.17f;
    block[0x26] = 0.2f; // 15% bluer: half a moon
    const float luminance = 0.17f + 0.0721f * 0.03f;
    wsmod_balance_sun(block, &gray, wsmod_daylight(block), 1.0f - wsmod_daylight(block), nullptr);
    CHECK(same(block[0x26], (0.2f + luminance) / 2));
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
        wsmod_balance_sky_haze(block, &balance, wsmod_daylight(block), 1.0f);
        CHECK(same(block[0x2e4 / 4], cases[i].after));
        block[0x2e4 / 4] = cases[i].haze;
        CHECK(memcmp(block, before, sizeof block) == 0);
    }
    float block[WSMOD_SUN_BLOCK_FLOATS];
    fill(block);
    wsmod_balance_sky_haze(block, &balance, 1.0f, 0.25f); // while the painted sky goes over into another
    CHECK(same(block[0x2e4 / 4], 0.075f));
}

/// A room with more light on its floor than the shade outdoors comes half way down to that, all of its light alike; the
/// way to its light, its haze, and the rest stay. A darker one stays as it is.
static void test_room() {
    static const float up[3] = {0.0f, 1.0f, 0.0f};
    float room[WSMOD_SUN_BLOCK_FLOATS];
    for (size_t i = 0; i < WSMOD_SUN_BLOCK_FLOATS; i++) {
        room[i] = 0.001f * (float)i;
    }
    for (size_t color = 0; color < 3; color++) {
        memset(&room[color * 12], 0, 9 * sizeof room[0]);
        room[color * 12] = 0.4f / 0.92f / 0.282095f;
        room[0x24 + color] = 0.33f / 0.83f; // 0.73 in all, as in Celestion
        room[0x2c + color] = up[color];
    }
    const WSModLightBalance balance = {.room_to_shade = 0.5f};
    static const float shades[4] = {0.64f, 0.28f, 0.73f, 1.1f}; // there at noon, at midnight; as bright, and brighter
    for (size_t which = 0; which < 4; which++) {
        const WSModGroundLight outdoors = {
                .open = {2.0f, 2.0f, 2.0f}, .shade = {shades[which], shades[which], shades[which]},
            };
        const float wanted = which < 2 ? (0.73f + shades[which]) / 2.0f / 0.73f : 1.0f;
        float block[WSMOD_SUN_BLOCK_FLOATS];
        memcpy(block, room, sizeof block);
        CHECK(fabsf(wsmod_balance_room(block, &balance, up, &outdoors) - wanted) < 1e-3f);
        for (size_t i = 0; i < WSMOD_SUN_BLOCK_FLOATS; i++) {
            const bool of_the_sky = i < 0x24 && i % 0x0c < 9;
            const bool of_the_light = (i >= 0x24 && i < 0x27) || (i >= 0x28 && i < 0x2b);
            CHECK(fabsf(block[i] - (of_the_sky || of_the_light ? wanted * room[i] : room[i])) < 2e-3f);
        }
    }
}

/// At night a bright sky loses light, but not below what a dark one has, which stays as it is. The moon's light stays;
/// by day nothing changes, and between them some.
static void test_dark_night() {
    static const float up[3] = {0.0f, 1.0f, 0.0f};
    const WSModLightBalance no_more = {.moon_saturation = 1.0f};
    static const float strengths[5] = {0.1f, 0.24f, 0.31f, 0.57f, 3.0f}; // two dark nights, two bright ones, and day
    for (size_t i = 0; i < 5; i++) {
        float before[WSMOD_SUN_BLOCK_FLOATS] = {};
        for (size_t color = 0; color < 3; color++) {
            before[color * 12] = strengths[i] / 0.282095f; // even
            before[0x24 + color] = 0.25f;
        }
        before[0x2d] = 1.0f; // from straight above
        const float day = wsmod_daylight(before);
        if (i < 3) {
            CHECK(day == 0.0f);
        }
        else if (i == 3) {
            CHECK(day > 0.2f && day < 0.6f);
        }
        else {
            CHECK(day == 1.0f);
        }
        float block[WSMOD_SUN_BLOCK_FLOATS];
        memcpy(block, before, sizeof block);
        wsmod_balance_sun(block, &no_more, day, 1.0f - day, nullptr);
        const float by_the_light = 0.14f + 0.86f * day;
        const float least = fminf(0.2f / strengths[i], 1.0f);
        for (unsigned color = 0; color < 3; color++) {
            const float kept = wsmod_sky_light(block, color, up) / wsmod_sky_light(before, color, up);
            CHECK(fabsf(kept - fmaxf(by_the_light, least)) < 0.001f);
            CHECK(same(block[0x24 + color], before[0x24 + color]));
        }
    }
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_sky_light();
    test_sun_from_sky();
    test_moved_sun();
    test_shade_gets_darker();
    test_left_alone();
    test_lamps();
    test_lamp_strength();
    test_ground();
    test_daylight();
    test_night();
    test_always_dark();
    test_dim_sun();
    test_sky_haze();
    test_room();
    test_dark_night();
    return check_report();
}
