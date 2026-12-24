// light_balance.c - sharing the light out (see light_balance.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "light_balance.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

// The sun's block, in floats: the sky's light as nine spherical-harmonic numbers a colour, the sun's colour, the way to
// it (in the camera's space) and how far its shadows are lifted (1: none).
static constexpr size_t SKY = 0x00;
static constexpr size_t SKY_COLOUR_STRIDE = 0x0c;
static constexpr size_t SKY_NUMBERS = 9;
static constexpr size_t SUN_COLOUR = 0x24;
static constexpr size_t HIGHLIGHT_COLOUR = 0x28;
static constexpr size_t TO_SUN = 0x2c;
static constexpr size_t SHADOW_LIFT = 0xad;
// where the haze starts and where it is complete, in metres
static constexpr size_t FOG_START = 0xae;
static constexpr size_t FOG_END = 0xaf;
/// How much of the sky the haze over it hides, 0 to 1.
static constexpr size_t SKY_HAZE = 0xb9;
/// The three colours' shares in the brightness.
static constexpr float BRIGHTNESS[3] = {0.2125f, 0.7154f, 0.0721f};
// where the fade that hides the edge of the drawn world is complete
static constexpr size_t VIEW_END = 0xbc;
/// Where the haze starts and is complete instead, in view distances.
static constexpr float HAZE_START_VIEWS = 2.0f;
static constexpr float HAZE_END_VIEWS = 4.0f;
/// The middle of a haze's start and end, in metres: up to the first it is a fog of the place's own, from the second on
/// the ordinary haze (the game's default goes from 50 to 700 m, so 375).
static constexpr float FOG_OF_A_PLACE = 250.0f;
static constexpr float ORDINARY_HAZE = 350.0f;
/// How much bluer than red and green, as a share of the blue, light has to be to be all moonlight. (Celestion's is .63
/// against .18.)
static constexpr float MOON_BLUE = 0.3f;

// What FUN_140262d50 multiplies the nine numbers by for the shaders: the even part; y, z and x; then xy, yz, zz, zx and
// xx - yy, where the zz number takes a third of itself off the even part, so that its average is 0.
static constexpr float EVEN = 0.28209481f;
static constexpr float ACROSS = 0.32573500f; // y and x with the other sign
static constexpr float PAIR = 0.27313712f; // yz and zx with the other sign
static constexpr float DEPTH_SQUARED = 0.23654369f;
static constexpr float DIFFERENCE = 0.13656856f;

/// What the sun has to give a surface facing it in place of 1 from the sky: the sky's light goes through a material's
/// sky colour (0.92 for most), the sun's through its curve (0.83 there, for the middle one of the game's 69 materials).
static constexpr float SUN_FOR_SKY = 0.92f / 0.83f;
// the light on what faces the sun (or moon), in the sun's measure: up to the first it is night, from the second on day
// (Celestion: 0.6 at midnight, 1.5 at noon)
static constexpr float NIGHT_LIGHT = 0.6f;
static constexpr float DAY_LIGHT = 1.4f;
/// However dark a night is, this much of the sky's light stays. Algoroc's are so bright that they count as a third of a
/// day, and keep as much; Celestion's, which count as none, would be black in the shade.
static constexpr float SKY_NIGHT_LEAST = 0.43f;
/// Shadows lifted by more than this: indoors.
static constexpr float INDOORS = 0.5f;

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
    const float* n = &block[SKY + colour * SKY_COLOUR_STRIDE];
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
static void take_source_out(float n[SKY_NUMBERS], const float to_source[3], const float light) {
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
        const float sky = wsmod_sky_light(block, colour, &block[TO_SUN]);
        light += BRIGHTNESS[colour] * (sky * SUN_FOR_SKY + block[SUN_COLOUR + colour]);
    }
    return fminf(fmaxf((light - NIGHT_LIGHT) / (DAY_LIGHT - NIGHT_LIGHT), 0.0f), 1.0f);
}

/// Mixes the sun's colour with a grey as bright, the more the darker and the bluer it is.
///
/// @param block       The block; changed.
/// @param saturation  How much of its colour the moonlight keeps.
/// @param day         How much of a day it is.
static void soften_moon(float block[WSMOD_SUN_BLOCK_FLOATS], const float saturation, const float day) {
    float* sun = &block[SUN_COLOUR];
    const float grey = BRIGHTNESS[0] * sun[0] + BRIGHTNESS[1] * sun[1] + BRIGHTNESS[2] * sun[2];
    const float bluer = sun[2] - fmaxf(sun[0], sun[1]);
    if (!(bluer > 0.0f)) {
        return; // no moonlight
    }
    const float moon = fminf(bluer / (sun[2] * MOON_BLUE), 1.0f);
    const float kept = 1.0f - (1.0f - saturation) * (1.0f - day) * moon;
    if (kept >= 1.0f) {
        return;
    }
    for (unsigned colour = 0; colour < 3; colour++) {
        sun[colour] = grey + (sun[colour] - grey) * kept;
    }
}

/// The source in the sky's light is as strong as makes the linear numbers' share along the way to the sun, half of it.
/// A sky that is darker towards the sun has none.
void wsmod_balance_sun(float block[WSMOD_SUN_BLOCK_FLOATS], const WSModLightBalance* balance) {
    if (block[SHADOW_LIFT] > INDOORS) {
        return;
    }
    const float day = wsmod_daylight(block);
    const float* to_sun = &block[TO_SUN];
    for (unsigned colour = 0; colour < 3; colour++) {
        float* n = &block[SKY + colour * SKY_COLOUR_STRIDE];
        const float facing_before = wsmod_sky_light(block, colour, to_sun);
        const float slope = ACROSS * (n[2] * to_sun[2] - n[1] * to_sun[1] - n[3] * to_sun[0]);
        const float all_there_is = 4.0f * EVEN * n[0]; // a source this strong is the whole sky
        const float source = fminf(2.0f * slope, all_there_is);
        if (source > 0.0f) {
            take_source_out(n, to_sun, source * balance->sun_from_sky * day);
        }
        for (size_t i = 0; i < SKY_NUMBERS; i++) {
            n[i] *= balance->sky;
        }
        const float lost = facing_before - wsmod_sky_light(block, colour, to_sun);
        if (lost > 0.0f) {
            block[SUN_COLOUR + colour] += lost * SUN_FOR_SKY;
        }
    }
    const float by_the_light = balance->sky_night + (1.0f - balance->sky_night) * day;
    const float dark = fmaxf(by_the_light, SKY_NIGHT_LEAST);
    for (unsigned colour = 0; colour < 3; colour++) {
        for (size_t i = 0; i < SKY_NUMBERS; i++) {
            block[SKY + colour * SKY_COLOUR_STRIDE + i] *= dark;
        }
    }
    soften_moon(block, balance->moon_saturation, day);
}

/// Multiplies all three alike, so the room keeps its colours.
void wsmod_balance_room(float block[WSMOD_SUN_BLOCK_FLOATS], const WSModLightBalance* balance, const float day) {
    const float strength = balance->room_night + (balance->room_day - balance->room_night) * day;
    for (size_t colour = 0; colour < 3; colour++) {
        for (size_t i = 0; i < SKY_NUMBERS; i++) {
            block[SKY + colour * SKY_COLOUR_STRIDE + i] *= strength;
        }
        block[SUN_COLOUR + colour] *= strength;
        block[HIGHLIGHT_COLOUR + colour] *= strength;
    }
}

/// By the middle of the two distances, which its thickness goes by.
float wsmod_haze_is_ordinary(const float block[WSMOD_SUN_BLOCK_FLOATS]) {
    const bool none = !(block[FOG_END] > block[FOG_START]);
    if (none || block[SHADOW_LIFT] > INDOORS) {
        return 0.0f;
    }
    const float middle = (block[FOG_START] + block[FOG_END]) * 0.5f;
    return fminf(fmaxf((middle - FOG_OF_A_PLACE) / (ORDINARY_HAZE - FOG_OF_A_PLACE), 0.0f), 1.0f);
}

/// Sets the two distances: how thick the haze is goes by the square of the distance over their mean.
void wsmod_balance_fog(float block[WSMOD_SUN_BLOCK_FLOATS], const WSModLightBalance* balance) {
    const float start = block[VIEW_END] * HAZE_START_VIEWS;
    const float end = block[VIEW_END] * HAZE_END_VIEWS;
    const float ordinary = wsmod_haze_is_ordinary(block);
    if (!balance->fog_to_view || ordinary == 0.0f || start + end <= block[FOG_START] + block[FOG_END]) {
        return;
    }
    block[FOG_START] += (start - block[FOG_START]) * ordinary;
    block[FOG_END] += (end - block[FOG_END]) * ordinary;
}

/// Raises it to that, less the darker it is; more stays.
void wsmod_balance_sky_haze(float block[WSMOD_SUN_BLOCK_FLOATS], const WSModLightBalance* balance) {
    block[SKY_HAZE] = fmaxf(block[SKY_HAZE], balance->sky_haze * wsmod_daylight(block));
}

/// How much of the strength asked for a lamp can have: it is not taken past the light that shows a white thing as
/// white. Bright grass is nearly pure green, and lost all its detail under a lamp that the game has there already.
///
/// @param block     Its block, as the game has it.
/// @param strength  How many times as strong it should be, over 1.
/// @return The share, 0 to 1.
static float share_of_boost(const unsigned char block[WSMOD_LAMP_BLOCK_BYTES], const float strength) {
    float strong;
    float ambient[3];
    float diffuse[3];
    memcpy(&strong, block + LAMP_STRENGTH, sizeof strong);
    memcpy(ambient, block + LAMP_AMBIENT, sizeof ambient);
    memcpy(diffuse, block + LAMP_DIFFUSE, sizeof diffuse);
    float brightest = 0.0f;
    for (size_t colour = 0; colour < 3; colour++) {
        brightest = fmaxf(brightest, (ambient[colour] + diffuse[colour]) * strong);
    }
    if (brightest * strength <= 1.0f) {
        return 1.0f;
    }
    return brightest < 1.0f ? (1.0f / brightest - 1.0f) / (strength - 1.0f) : 0.0f;
}

/// Multiplies the strength, and the two distances of a lamp that shines from a point (further is brighter near it too).
void wsmod_balance_lamp(unsigned char block[WSMOD_LAMP_BLOCK_BYTES], float strength, float reach) {
    if (strength > 1.0f) {
        const float share = share_of_boost(block, strength);
        strength = 1.0f + (strength - 1.0f) * share;
        reach = 1.0f + (reach - 1.0f) * share;
    }
    float strong;
    memcpy(&strong, block + LAMP_STRENGTH, sizeof strong);
    strong *= strength;
    memcpy(block + LAMP_STRENGTH, &strong, sizeof strong);
    int32_t kind;
    memcpy(&kind, block + LAMP_KIND, sizeof kind);
    if (kind < 0 || kind > LAST_POINT_KIND) {
        return;
    }
    float distances[2];
    static_assert(LAMP_GONE_AT == LAMP_FULL_TO + sizeof distances[0], "the two are next to each other");
    memcpy(distances, block + LAMP_FULL_TO, sizeof distances);
    distances[0] *= reach;
    distances[1] *= reach;
    memcpy(block + LAMP_FULL_TO, distances, sizeof distances);
}
