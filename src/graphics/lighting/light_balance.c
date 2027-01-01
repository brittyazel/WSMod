// light_balance.c - sharing the light out (see light_balance.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "light_balance.h"

#include "../../platform/game/shading.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

/// The three colors' shares in the brightness.
static constexpr float BRIGHTNESS[3] = {WSMOD_EYE_RED, WSMOD_EYE_GREEN, WSMOD_EYE_BLUE};
/// How much bluer than red and green, as a share of the blue, light has to be to be all moonlight. (Celestion's is .63
/// against .18.)
static constexpr float MOON_BLUE = 0.3f;

// What FUN_140262d50 multiplies the nine numbers by for the shaders: the even part; y, z, and x; then xy, yz, zz, zx,
// and xx - yy, where the zz number takes a third of itself off the even part, so that its average is 0.
static constexpr float EVEN = WSMOD_SKY_EVEN;
static constexpr float ACROSS = WSMOD_SKY_ACROSS; // y and x with the other sign
static constexpr float PAIR = WSMOD_SKY_PAIR; // yz and zx with the other sign
static constexpr float DEPTH_SQUARED = WSMOD_SKY_DEPTH_SQUARED;
static constexpr float DIFFERENCE = WSMOD_SKY_DIFFERENCE;

/// What the sun has to give a surface facing it in place of 1 from the sky: the sky's light goes through a material's
/// sky color (0.92 for most), the sun's through its curve (0.83 there, for the middle one of the game's 69 materials).
static constexpr float SUN_FOR_SKY = WSMOD_MATERIAL_SKY / WSMOD_MATERIAL_SUN;
// the light on what faces the sun (or moon), in the sun's measure: up to the first it is night, from the second on day
// (Celestion: 0.6 at midnight, 1.5 at noon)
static constexpr float NIGHT_LIGHT = 0.6f;
static constexpr float DAY_LIGHT = 1.4f;
/// A night's sky keeps at least this much light, all around. Bright nights (Algoroc's are 0.57 in the game) come down
/// to it, dark ones (Celestion's, 0.24) a part of the way: at 0.10 those were too dark. Chosen in the game.
static constexpr float NIGHT_SKY_LEAST = 0.2f;
/// How dusk gets there: this share of the sky's light and what the day adds to it. No night of the game's is so bright
/// that it comes down to this share alone (that takes 1.43).
static constexpr float DUSK_SKY = 0.14f;
// A lamp's block, in bytes: its kind (0-2 shine from a point, 3 and 4 light a box), its strength, and how far away it
// is at full strength and gone.
static constexpr size_t LAMP_KIND = 0x48;
static constexpr size_t LAMP_STRENGTH = 0x4c;
static constexpr size_t LAMP_AMBIENT = 0x50; ///< Its colors, three floats each: on all sides of a thing, ...
static constexpr size_t LAMP_DIFFUSE = 0x60; ///< ... and on what faces it.
static constexpr size_t LAMP_FULL_TO = 0x98;
static constexpr size_t LAMP_GONE_AT = 0x9c;
static constexpr int32_t LAST_POINT_KIND = 2;

/// Adds the nine numbers up as the shaders do.
float wsmod_sky_light(const float block[WSMOD_SUN_BLOCK_FLOATS], const unsigned color, const float normal[3]) {
    const float* numbers = &block[WSMOD_SUN_BLOCK_SKY + color * WSMOD_SUN_BLOCK_SKY_STRIDE];
    const float x = normal[0];
    const float y = normal[1];
    const float z = normal[2];
    const float linear = ACROSS * (numbers[2] * z - numbers[1] * y - numbers[3] * x);
    const float pairs = PAIR * (numbers[4] * x * y - numbers[5] * y * z - numbers[7] * z * x);
    const float squares = DEPTH_SQUARED * numbers[6] * (z * z - 1.0f / 3.0f) +
        DIFFERENCE * numbers[8] * (x * x - y * y);
    return EVEN * numbers[0] + linear + pairs + squares;
}

/// Takes the light of a source in one direction out of a color of the sky: what max(0, cosine) is in nine numbers, a
/// quarter evenly, half the cosine, and 5/16 of (its square - 1/3). What faces away from the source keeps its light.
///
/// @param numbers    The color's nine numbers; changed.
/// @param to_source  The way to the source, of length 1.
/// @param light      The light it gives a surface facing it.
static void take_source_out(float numbers[WSMOD_SUN_BLOCK_SKY_NUMBERS], const float to_source[3], const float light) {
    const float x = to_source[0];
    const float y = to_source[1];
    const float z = to_source[2];
    const float linear = light * 0.5f;
    const float square = light * 0.3125f;
    numbers[0] -= light * 0.25f / EVEN;
    numbers[1] += linear * y / ACROSS;
    numbers[2] -= linear * z / ACROSS;
    numbers[3] += linear * x / ACROSS;
    numbers[4] -= square * 2.0f * x * y / PAIR;
    numbers[5] += square * 2.0f * y * z / PAIR;
    numbers[6] -= square * 1.5f * (z * z - 1.0f / 3.0f) / DEPTH_SQUARED;
    numbers[7] += square * 2.0f * z * x / PAIR;
    numbers[8] -= square * 0.5f * (x * x - y * y) / DIFFERENCE;
}

/// Takes the light on a surface facing the sun: moving light from the sky to the sun leaves that as it is.
float wsmod_daylight(const float block[WSMOD_SUN_BLOCK_FLOATS]) {
    float light = 0.0f;
    for (unsigned color = 0; color < 3; color++) {
        const float sky = wsmod_sky_light(block, color, &block[WSMOD_SUN_BLOCK_TO_SUN]);
        light += BRIGHTNESS[color] * (sky * SUN_FOR_SKY + block[WSMOD_SUN_BLOCK_SUN + color]);
    }
    return fminf(fmaxf((light - NIGHT_LIGHT) / (DAY_LIGHT - NIGHT_LIGHT), 0.0f), 1.0f);
}

/// Mixes a color with a gray as bright.
///
/// @param color  The color; changed.
/// @param kept   How much of it stays, 0 to 1.
static void toward_gray(float color[3], const float kept) {
    const float gray = BRIGHTNESS[0] * color[0] + BRIGHTNESS[1] * color[1] + BRIGHTNESS[2] * color[2];
    for (size_t i = 0; i < 3; i++) {
        color[i] = gray + (color[i] - gray) * kept;
    }
}

/// Grays the sun's color, the more the darker and the bluer it is, and its highlights' as much: they stayed blue on
/// gray ground.
///
/// @param block       The block; changed.
/// @param saturation  How much of its color the moonlight keeps.
/// @param night       How much of a night it is.
static void soften_moon(float block[WSMOD_SUN_BLOCK_FLOATS], const float saturation, const float night) {
    const float* sun = &block[WSMOD_SUN_BLOCK_SUN];
    const float bluer = sun[2] - fmaxf(sun[0], sun[1]);
    if (!(bluer > 0.0f)) {
        return; // no moonlight
    }
    const float moon = fminf(bluer / (sun[2] * MOON_BLUE), 1.0f);
    const float kept = 1.0f - (1.0f - saturation) * night * moon;
    if (kept >= 1.0f) {
        return;
    }
    toward_gray(&block[WSMOD_SUN_BLOCK_SUN], kept);
    toward_gray(&block[WSMOD_SUN_BLOCK_HIGHLIGHT], kept);
}

/// The source in the sky's light is as strong as makes the linear numbers' share along the way to the sun, half of it.
/// A sky that is darker toward the sun has none.
void wsmod_balance_sun(float block[WSMOD_SUN_BLOCK_FLOATS], const WSModLightBalance* balance, const float day,
                       const float night, const WSModGamesSun* games) {
    if (block[WSMOD_SUN_BLOCK_SHADOW_LIFT] > WSMOD_SUN_BLOCK_INDOORS) {
        return;
    }
    const float* to_sun = games ? games->to_sun : &block[WSMOD_SUN_BLOCK_TO_SUN];
    const float for_the_sun = SUN_FOR_SKY * (games ? games->strength : 1.0f);
    for (unsigned color = 0; color < 3; color++) {
        float* numbers = &block[WSMOD_SUN_BLOCK_SKY + color * WSMOD_SUN_BLOCK_SKY_STRIDE];
        const float facing_before = wsmod_sky_light(block, color, to_sun);
        const float slope = ACROSS * (numbers[2] * to_sun[2] - numbers[1] * to_sun[1] - numbers[3] * to_sun[0]);
        const float all_there_is = 4.0f * EVEN * numbers[0]; // a source this strong is the whole sky
        const float source = fminf(2.0f * slope, all_there_is);
        if (source > 0.0f) {
            take_source_out(numbers, to_sun, source * balance->sun_from_sky * day);
        }
        const float lost = facing_before - wsmod_sky_light(block, color, to_sun);
        if (lost > 0.0f) {
            block[WSMOD_SUN_BLOCK_SUN + color] += lost * for_the_sun;
        }
    }
    const float by_the_hour = 1.0f - (1.0f - DUSK_SKY) * night;
    float all_around = 0.0f; // the sky's light on average
    for (unsigned color = 0; color < 3; color++) {
        all_around += BRIGHTNESS[color] * EVEN * block[WSMOD_SUN_BLOCK_SKY + color * WSMOD_SUN_BLOCK_SKY_STRIDE];
    }
    const float least = all_around > NIGHT_SKY_LEAST ? NIGHT_SKY_LEAST / all_around : 1.0f;
    const float dark = fmaxf(by_the_hour, least);
    for (unsigned color = 0; color < 3; color++) {
        for (size_t i = 0; i < WSMOD_SUN_BLOCK_SKY_NUMBERS; i++) {
            block[WSMOD_SUN_BLOCK_SKY + color * WSMOD_SUN_BLOCK_SKY_STRIDE + i] *= dark;
        }
    }
    soften_moon(block, balance->moon_saturation, night);
}

/// The sky's light through a material's color for it, and the sun's by how high it stands.
WSModGroundLight wsmod_ground_light(const float block[WSMOD_SUN_BLOCK_FLOATS], const float up[3]) {
    const float* to_sun = &block[WSMOD_SUN_BLOCK_TO_SUN];
    const float height = fmaxf(up[0] * to_sun[0] + up[1] * to_sun[1] + up[2] * to_sun[2], 0.0f);
    WSModGroundLight light;
    for (unsigned color = 0; color < 3; color++) {
        light.shade[color] = fmaxf(wsmod_sky_light(block, color, up), 0.0f) * WSMOD_MATERIAL_SKY;
        light.open[color] = light.shade[color] + block[WSMOD_SUN_BLOCK_SUN + color] * height * WSMOD_MATERIAL_SUN;
    }
    return light;
}

/// How bright a light is to the eye.
///
/// @param light  Its red, green, and blue.
/// @return It.
static float brightness_of(const float light[3]) {
    return BRIGHTNESS[0] * light[0] + BRIGHTNESS[1] * light[1] + BRIGHTNESS[2] * light[2];
}

/// Multiplies all three alike, so the room keeps its colors.
float wsmod_balance_room(float block[WSMOD_SUN_BLOCK_FLOATS], const WSModLightBalance* balance, const float up[3],
                         const WSModGroundLight* ground) {
    const WSModGroundLight inside = wsmod_ground_light(block, up);
    const float floor = brightness_of(inside.open);
    const float over = floor - brightness_of(ground->shade);
    if (!(over > 0.0f)) {
        return 1.0f;
    }
    const float strength = 1.0f - balance->room_to_shade * over / floor;
    for (size_t color = 0; color < 3; color++) {
        for (size_t i = 0; i < WSMOD_SUN_BLOCK_SKY_NUMBERS; i++) {
            block[WSMOD_SUN_BLOCK_SKY + color * WSMOD_SUN_BLOCK_SKY_STRIDE + i] *= strength;
        }
        block[WSMOD_SUN_BLOCK_SUN + color] *= strength;
        block[WSMOD_SUN_BLOCK_HIGHLIGHT + color] *= strength;
    }
    return strength;
}

/// Raises it to that, less the darker it is and the less of the sky is painted; more stays.
void wsmod_balance_sky_haze(float block[WSMOD_SUN_BLOCK_FLOATS], const WSModLightBalance* balance, const float day,
                            const float painted) {
    block[WSMOD_SUN_BLOCK_SKY_HAZE] = fmaxf(block[WSMOD_SUN_BLOCK_SKY_HAZE], balance->sky_haze * day * painted);
}

/// How strong a lamp may be: as much as fits between the light on the ground and the most there may be, in the color
/// where that is least.
///
/// @param block    Its block, as the game has it.
/// @param balance  The most there may be, and the lamp's limits.
/// @param ground   The light on the ground.
/// @return How many times as strong as the game's.
static float lamp_strength(const unsigned char block[WSMOD_LAMP_BLOCK_BYTES], const WSModLightBalance* balance,
                           const WSModGroundLight* ground) {
    float strong;
    float ambient[3];
    float diffuse[3];
    memcpy(&strong, block + LAMP_STRENGTH, sizeof strong);
    memcpy(ambient, block + LAMP_AMBIENT, sizeof ambient);
    memcpy(diffuse, block + LAMP_DIFFUSE, sizeof diffuse);
    float strength = balance->lamp_most;
    for (size_t color = 0; color < 3; color++) {
        const float lamp = (ambient[color] + diffuse[color]) * strong;
        if (lamp > 0.0f) {
            strength = fminf(strength, (balance->ground_most - ground->open[color]) / lamp);
        }
    }
    return fmaxf(strength, balance->lamp_least);
}

/// Multiplies the strength, and the two distances of a lamp that shines from a point (further is brighter near it too).
void wsmod_balance_lamp(unsigned char block[WSMOD_LAMP_BLOCK_BYTES], const WSModLightBalance* balance,
                        const WSModGroundLight* ground) {
    float strong;
    memcpy(&strong, block + LAMP_STRENGTH, sizeof strong);
    strong *= lamp_strength(block, balance, ground);
    memcpy(block + LAMP_STRENGTH, &strong, sizeof strong);
    int32_t kind;
    memcpy(&kind, block + LAMP_KIND, sizeof kind);
    if (kind < 0 || kind > LAST_POINT_KIND) {
        return;
    }
    float distances[2];
    static_assert(LAMP_GONE_AT == LAMP_FULL_TO + sizeof distances[0], "the two are next to each other");
    memcpy(distances, block + LAMP_FULL_TO, sizeof distances);
    distances[0] *= balance->lamp_reach;
    distances[1] *= balance->lamp_reach;
    memcpy(block + LAMP_FULL_TO, distances, sizeof distances);
}
