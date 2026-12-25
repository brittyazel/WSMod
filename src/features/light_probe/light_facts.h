// light_facts - what a lighting draw is, and what its constants say about the light
//
// The game's sun and sky shader (LightSunSkyPS) has the sun and the sky in its second constant buffer, in the camera's
// space: rows 0-6 the sky's light as nine spherical-harmonic terms a colour, 7 the way to the sun, 8 the sun's colour
// (and in .w how far its shadows are lifted), 9 its highlight's. From these this works out how strong the two are next
// to each other. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHT_PROBE_LIGHT_FACTS_H
#define WSMOD_LIGHT_PROBE_LIGHT_FACTS_H

#include "../../platform/game/lighting_shaders.h"

/// The parts of the game's lighting that are timed apart.
typedef enum {
    WSMOD_LIGHT_NONE, ///< Not the scene's lighting.
    WSMOD_LIGHT_SUN, ///< Sun and sky on the scene.
    WSMOD_LIGHT_SUN_PLANTS, ///< Sun and sky on the grass and small plants (a second round, on another target).
    WSMOD_LIGHT_WATER, ///< Sun and sky on the water's surface.
    WSMOD_LIGHT_LAMPS, ///< Lamps: marking their volumes and lighting them.
    WSMOD_LIGHT_KINDS,
} WSModLightKind;

/// How many rows of the sun and sky shader's second constant buffer wsmod_sun_facts reads.
constexpr unsigned WSMOD_SUN_ROWS = 10;

/// What a draw is made with and into.
typedef struct {
    WSModLightingShader shader;
    float viewport_width;
    float viewport_height;
    unsigned target_width;
    unsigned target_height;
    bool first_target; ///< Its target is the first that sun and sky were drawn into this frame.
} WSModLightDraw;

/// Call to know which part of the lighting a draw is. The character portraits, lit through a small viewport, are none.
///
/// @param draw  The draw.
/// @return The part.
[[nodiscard]] WSModLightKind wsmod_light_kind(const WSModLightDraw* draw);

/// The sun and the sky. Brightnesses are as the eye sees them (platform/game/shading), of the game's numbers.
typedef struct {
    float sun[3]; ///< The sun's colour.
    float sun_brightness;
    float shadow_lift; ///< 0: full shadows; 1: none.
    float to_sun[3]; ///< The way to it in the camera's space (x right, y up, z back).
    float sky[3]; ///< The sky's light averaged over all directions.
    float sky_brightness;
    float sun_to_sky; ///< sun_brightness by sky_brightness; 0 without a sky.
} WSModSunFacts;

/// Call to work them out.
///
/// @param rows   The constant buffer's first WSMOD_SUN_ROWS rows.
/// @param facts  Receives them.
void wsmod_sun_facts(const float rows[][4], WSModSunFacts* facts);

#endif
