// light_facts.c - telling the draws apart, and the sun and sky from their constants (see light_facts.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "light_facts.h"

#include "../../platform/game/shading.h"

/// A target or viewport smaller than this, in either direction, is not the scene's.
static constexpr unsigned MIN_SCENE_SIZE = 256;

/// By the shader; the plants' round by its target, the water by its variants (they read a distance, not a depth).
WSModLightKind wsmod_light_kind(const WSModLightDraw* draw) {
    const float smallest = (float)MIN_SCENE_SIZE;
    if (draw->target_width < MIN_SCENE_SIZE || draw->target_height < MIN_SCENE_SIZE ||
        draw->viewport_width < smallest || draw->viewport_height < smallest) {
        return WSMOD_LIGHT_NONE;
    }
    switch (draw->shader.role) {
    case WSMOD_LIGHTING_SUN_DEPTH:
        return draw->first_target ? WSMOD_LIGHT_SUN : WSMOD_LIGHT_SUN_PLANTS;
    case WSMOD_LIGHTING_SUN:
        return WSMOD_LIGHT_WATER;
    case WSMOD_LIGHTING_FILL:
    case WSMOD_LIGHTING_POINT:
        return WSMOD_LIGHT_LAMPS;
    case WSMOD_LIGHTING_NONE:
        break;
    }
    return WSMOD_LIGHT_NONE;
}

/// A color's brightness.
///
/// @param color  Red, green, blue.
/// @return Its brightness.
static float brightness(const float color[3]) {
    return WSMOD_EYE_RED * color[0] + WSMOD_EYE_GREEN * color[1] + WSMOD_EYE_BLUE * color[2];
}

/// The sky's average over all directions n: the shader adds dot(row 0-2, (n, 1)), dot(row 3-5, (xy, yz, zz, zx)) and
/// row 6 * (xx - yy) for red, green, and blue. Of these only the constant and zz, a third on average, do not cancel.
void wsmod_sun_facts(const float rows[][4], WSModSunFacts* facts) {
    for (unsigned color = 0; color < 3; color++) {
        facts->sun[color] = rows[8][color];
        facts->to_sun[color] = rows[7][color];
        facts->sky[color] = rows[color][3] + rows[3 + color][2] / 3.0f;
    }
    facts->shadow_lift = rows[8][3];
    facts->sun_brightness = brightness(facts->sun);
    facts->sky_brightness = brightness(facts->sky);
    facts->sun_to_sky = facts->sky_brightness > 0.0f ? facts->sun_brightness / facts->sky_brightness : 0.0f;
}
