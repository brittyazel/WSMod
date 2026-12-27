// light_balance.c - sharing the light out (see light_balance.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "light_balance.h"

#include "../../platform/game/shading.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

/// The three colours' shares in the brightness.
static constexpr float BRIGHTNESS[3] = {WSMOD_EYE_RED, WSMOD_EYE_GREEN, WSMOD_EYE_BLUE};
/// How much bluer than red and green, as a share of the blue, light has to be to be all moonlight. (Celestion's is .63
/// against .18.)
static constexpr float MOON_BLUE = 0.3f;

// What FUN_140262d50 multiplies the nine numbers by for the shaders: the even part; y, z and x; then xy, yz, zz, zx and
// xx - yy, where the zz number takes a third of itself off the even part, so that its average is 0.
static constexpr float EVEN = WSMOD_SKY_EVEN;
static constexpr float ACROSS = WSMOD_SKY_ACROSS; // y and x with the other sign
static constexpr float PAIR = WSMOD_SKY_PAIR; // yz and zx with the other sign
static constexpr float DEPTH_SQUARED = WSMOD_SKY_DEPTH_SQUARED;
static constexpr float DIFFERENCE = WSMOD_SKY_DIFFERENCE;

/// What the sun has to give a surface facing it in place of 1 from the sky: the sky's light goes through a material's
/// sky colour (0.92 for most), the sun's through its curve (0.83 there, for the middle one of the game's 69 materials).
static constexpr float SUN_FOR_SKY = WSMOD_MATERIAL_SKY / WSMOD_MATERIAL_SUN;
// the light on what faces the sun (or moon), in the sun's measure: up to the first it is night, from the second on day
// (Celestion: 0.6 at midnight, 1.5 at noon)
static constexpr float NIGHT_LIGHT = 0.6f;
static constexpr float DAY_LIGHT = 1.4f;
/// A night's sky keeps at least this much light, all round. Bright nights (Algoroc's are 0.57 in the game) come down to
/// it, dark ones (Celestion's, 0.24) a part of the way: at 0.10 those were too dark. Chosen in the game.
static constexpr float NIGHT_SKY_LEAST = 0.2f;
/// How dusk gets there: this share of the sky's light and what the day adds to it. No night of the game's is so bright
/// that it comes down to this share alone (that takes 1.43).
static constexpr float DUSK_SKY = 0.14f;
// A lamp's block, in bytes: its kind (0-2 shine from a point, 3 and 4 light a box), its strength, and how far away it
// is at full strength and gone.
static constexpr size_t LAMP_KIND = 0x48;
static constexpr size_t LAMP_STRENGTH = 0x4c;
static constexpr size_t LAMP_AMBIENT = 0x50; ///< Its colours, three floats each: on all sides of a thing, ...
static constexpr size_t LAMP_DIFFUSE = 0x60; ///< ... and on what faces it.
static constexpr size_t LAMP_FULL_TO = 0x98;
static constexpr size_t LAMP_GONE_AT = 0x9c;
static constexpr int32_t LAST_POINT_KIND = 2;

/// Adds the nine numbers up as the shaders do.
float wsmod_sky_light(const float block[WSMOD_SUN_BLOCK_FLOATS], const unsigned colour, const float normal[3]) {
    const float* n = &block[WSMOD_SUN_BLOCK_SKY + colour * WSMOD_SUN_BLOCK_SKY_STRIDE];
    const float x = normal[0];
    const float y = normal[1];
    const float z = normal[2];
    const float linear = ACROSS * (n[2] * z - n[1] * y - n[3] * x);
    const float pairs = PAIR * (n[4] * x * y - n[5] * y * z - n[7] * z * x);
    const float squares = DEPTH_SQUARED * n[6] * (z * z - 1.0f / 3.0f) + DIFFERENCE * n[8] * (x * x - y * y);
    return EVEN * n[0] + linear + pairs + squares;
}

/// Takes the light of a source in one direction out of a colour of the sky: what max(0, cosine) is in nine numbers, a
/// quarter evenly, half the cosine and 5/16 of (its square - 1/3). What faces away from the source keeps its light.
///
/// @param n          The colour's nine numbers; changed.
/// @param to_source  The way to the source, of length 1.
/// @param light      The light it gives a surface facing it.
static void take_source_out(float n[WSMOD_SUN_BLOCK_SKY_NUMBERS], const float to_source[3], const float light) {
    const float x = to_source[0];
    const float y = to_source[1];
    const float z = to_source[2];
    const float linear = light * 0.5f;
    const float square = light * 0.3125f;
    n[0] -= light * 0.25f / EVEN;
    n[1] += linear * y / ACROSS;
    n[2] -= linear * z / ACROSS;
    n[3] += linear * x / ACROSS;
    n[4] -= square * 2.0f * x * y / PAIR;
    n[5] += square * 2.0f * y * z / PAIR;
    n[6] -= square * 1.5f * (z * z - 1.0f / 3.0f) / DEPTH_SQUARED;
    n[7] += square * 2.0f * z * x / PAIR;
    n[8] -= square * 0.5f * (x * x - y * y) / DIFFERENCE;
}

/// Takes the light on a surface facing the sun: moving light from the sky to the sun leaves that as it is.
float wsmod_daylight(const float block[WSMOD_SUN_BLOCK_FLOATS]) {
    float light = 0.0f;
    for (unsigned colour = 0; colour < 3; colour++) {
        const float sky = wsmod_sky_light(block, colour, &block[WSMOD_SUN_BLOCK_TO_SUN]);
        light += BRIGHTNESS[colour] * (sky * SUN_FOR_SKY + block[WSMOD_SUN_BLOCK_SUN + colour]);
    }
    return fminf(fmaxf((light - NIGHT_LIGHT) / (DAY_LIGHT - NIGHT_LIGHT), 0.0f), 1.0f);
}

/// Mixes a colour with a grey as bright.
///
/// @param colour  The colour; changed.
/// @param kept    How much of it stays, 0 to 1.
static void towards_grey(float colour[3], const float kept) {
    const float grey = BRIGHTNESS[0] * colour[0] + BRIGHTNESS[1] * colour[1] + BRIGHTNESS[2] * colour[2];
    for (size_t i = 0; i < 3; i++) {
        colour[i] = grey + (colour[i] - grey) * kept;
    }
}

/// Greys the sun's colour, the more the darker and the bluer it is, and its highlights' as much: they stayed blue on
/// grey ground.
///
/// @param block       The block; changed.
/// @param saturation  How much of its colour the moonlight keeps.
/// @param day         How much of a day it is.
static void soften_moon(float block[WSMOD_SUN_BLOCK_FLOATS], const float saturation, const float day) {
    const float* sun = &block[WSMOD_SUN_BLOCK_SUN];
    const float bluer = sun[2] - fmaxf(sun[0], sun[1]);
    if (!(bluer > 0.0f)) {
        return; // no moonlight
    }
    const float moon = fminf(bluer / (sun[2] * MOON_BLUE), 1.0f);
    const float kept = 1.0f - (1.0f - saturation) * (1.0f - day) * moon;
    if (kept >= 1.0f) {
        return;
    }
    towards_grey(&block[WSMOD_SUN_BLOCK_SUN], kept);
    towards_grey(&block[WSMOD_SUN_BLOCK_HIGHLIGHT], kept);
}

/// The source in the sky's light is as strong as makes the linear numbers' share along the way to the sun, half of it.
/// A sky that is darker towards the sun has none.
void wsmod_balance_sun(float block[WSMOD_SUN_BLOCK_FLOATS], const WSModLightBalance* balance, const float day,
                       const WSModGamesSun* games) {
    if (block[WSMOD_SUN_BLOCK_SHADOW_LIFT] > WSMOD_SUN_BLOCK_INDOORS) {
        return;
    }
    const float* to_sun = games ? games->to_sun : &block[WSMOD_SUN_BLOCK_TO_SUN];
    const float for_the_sun = SUN_FOR_SKY * (games ? games->strength : 1.0f);
    for (unsigned colour = 0; colour < 3; colour++) {
        float* n = &block[WSMOD_SUN_BLOCK_SKY + colour * WSMOD_SUN_BLOCK_SKY_STRIDE];
        const float facing_before = wsmod_sky_light(block, colour, to_sun);
        const float slope = ACROSS * (n[2] * to_sun[2] - n[1] * to_sun[1] - n[3] * to_sun[0]);
        const float all_there_is = 4.0f * EVEN * n[0]; // a source this strong is the whole sky
        const float source = fminf(2.0f * slope, all_there_is);
        if (source > 0.0f) {
            take_source_out(n, to_sun, source * balance->sun_from_sky * day);
        }
        const float lost = facing_before - wsmod_sky_light(block, colour, to_sun);
        if (lost > 0.0f) {
            block[WSMOD_SUN_BLOCK_SUN + colour] += lost * for_the_sun;
        }
    }
    const float by_the_light = DUSK_SKY + (1.0f - DUSK_SKY) * day;
    float all_round = 0.0f; // the sky's light on average
    for (unsigned colour = 0; colour < 3; colour++) {
        all_round += BRIGHTNESS[colour] * EVEN * block[WSMOD_SUN_BLOCK_SKY + colour * WSMOD_SUN_BLOCK_SKY_STRIDE];
    }
    const float least = all_round > NIGHT_SKY_LEAST ? NIGHT_SKY_LEAST / all_round : 1.0f;
    const float dark = fmaxf(by_the_light, least);
    for (unsigned colour = 0; colour < 3; colour++) {
        for (size_t i = 0; i < WSMOD_SUN_BLOCK_SKY_NUMBERS; i++) {
            block[WSMOD_SUN_BLOCK_SKY + colour * WSMOD_SUN_BLOCK_SKY_STRIDE + i] *= dark;
        }
    }
    soften_moon(block, balance->moon_saturation, day);
}

/// The sky's light through a material's colour for it, and the sun's by how high it stands.
WSModGroundLight wsmod_ground_light(const float block[WSMOD_SUN_BLOCK_FLOATS], const float up[3]) {
    const float* to_sun = &block[WSMOD_SUN_BLOCK_TO_SUN];
    const float height = fmaxf(up[0] * to_sun[0] + up[1] * to_sun[1] + up[2] * to_sun[2], 0.0f);
    WSModGroundLight light;
    for (unsigned colour = 0; colour < 3; colour++) {
        light.shade[colour] = fmaxf(wsmod_sky_light(block, colour, up), 0.0f) * WSMOD_MATERIAL_SKY;
        light.open[colour] = light.shade[colour] + block[WSMOD_SUN_BLOCK_SUN + colour] * height * WSMOD_MATERIAL_SUN;
    }
    return light;
}

/// How bright a light is to the eye.
///
/// @param light  Its red, green and blue.
/// @return It.
static float brightness_of(const float light[3]) {
    return BRIGHTNESS[0] * light[0] + BRIGHTNESS[1] * light[1] + BRIGHTNESS[2] * light[2];
}

/// Multiplies all three alike, so the room keeps its colours.
float wsmod_balance_room(float block[WSMOD_SUN_BLOCK_FLOATS], const WSModLightBalance* balance, const float up[3],
                         const WSModGroundLight* ground) {
    const WSModGroundLight inside = wsmod_ground_light(block, up);
    const float floor = brightness_of(inside.open);
    const float over = floor - brightness_of(ground->shade);
    if (!(over > 0.0f)) {
        return 1.0f;
    }
    const float strength = 1.0f - balance->room_to_shade * over / floor;
    for (size_t colour = 0; colour < 3; colour++) {
        for (size_t i = 0; i < WSMOD_SUN_BLOCK_SKY_NUMBERS; i++) {
            block[WSMOD_SUN_BLOCK_SKY + colour * WSMOD_SUN_BLOCK_SKY_STRIDE + i] *= strength;
        }
        block[WSMOD_SUN_BLOCK_SUN + colour] *= strength;
        block[WSMOD_SUN_BLOCK_HIGHLIGHT + colour] *= strength;
    }
    return strength;
}

/// Raises it to that, less the darker it is and the less of the sky is painted; more stays.
void wsmod_balance_sky_haze(float block[WSMOD_SUN_BLOCK_FLOATS], const WSModLightBalance* balance, const float day,
                            const float painted) {
    block[WSMOD_SUN_BLOCK_SKY_HAZE] = fmaxf(block[WSMOD_SUN_BLOCK_SKY_HAZE], balance->sky_haze * day * painted);
}

/// How strong a lamp may be: as much as fits between the light on the ground and the most there may be, in the colour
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
    for (size_t colour = 0; colour < 3; colour++) {
        const float lamp = (ambient[colour] + diffuse[colour]) * strong;
        if (lamp > 0.0f) {
            strength = fminf(strength, (balance->ground_most - ground->open[colour]) / lamp);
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
