// overcast.c - see overcast.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "overcast.h"

#include "../../../platform/game/shading.h"

/// What is left of each under a wholly gray sky, 1 for all of it.
static constexpr float LIGHT_KEPT = 0.75f; ///< Of the sky's light on things.
static constexpr float WAYS_KEPT = 0.35f; ///< And of how much more of it comes from one side than from another.
static constexpr float BACKDROP_KEPT = 0.7f;
static constexpr float SUN_KEPT = 0.2f;
static constexpr float HIGHLIGHT_KEPT = 0.1f;
static constexpr float THING_KEPT = 0.65f;
static constexpr float HAZE_START_KEPT = 0.5f;
static constexpr float HAZE_END_KEPT = 0.7f;
/// How much of their color things and the sky lose.
static constexpr float PALER = 0.7f;

/// What is left of something.
///
/// @param kept    What is left of it under a wholly gray sky.
/// @param clouds  How gray it is.
/// @return The share, 1 under a clear one.
static float left_of(const float kept, const float clouds) {
    return 1.0f + (kept - 1.0f) * clouds;
}

/// Pales and dims a color.
///
/// @param red     Its red; changed, as are the next two.
/// @param green   Its green.
/// @param blue    Its blue.
/// @param paler   How much of the color goes, 0 to 1. The brightness stays.
/// @param kept    How much of the brightness stays.
static void pale(float* red, float* green, float* blue, const float paler, const float kept) {
    const float gray = *red * WSMOD_EYE_RED + *green * WSMOD_EYE_GREEN + *blue * WSMOD_EYE_BLUE;
    *red = (*red + (gray - *red) * paler) * kept;
    *green = (*green + (gray - *green) * paler) * kept;
    *blue = (*blue + (gray - *blue) * paler) * kept;
}

/// The same for each of a light's nine numbers.
///
/// @param light      The light; changed.
/// @param clouds     How gray the sky is.
/// @param kept       What is left of the light on average.
/// @param ways_kept  What is left of the other numbers.
static void pale_all(float light[WSMOD_SKY_LIGHT_COLORS][WSMOD_SKY_LIGHT_STRIDE], const float clouds,
                     const float kept, const float ways_kept) {
    static constexpr size_t NUMBERS = 9;
    for (size_t i = 0; i < NUMBERS; i++) {
        pale(&light[0][i], &light[1][i], &light[2][i], PALER * clouds, i == 0 ? kept : ways_kept);
    }
}

/// Dimmer, and more alike from all sides.
void wsmod_overcast_light(float light[WSMOD_SKY_LIGHT_COLORS][WSMOD_SKY_LIGHT_STRIDE], const float clouds) {
    const float kept = left_of(LIGHT_KEPT, clouds);
    pale_all(light, clouds, kept, kept * left_of(WAYS_KEPT, clouds));
}

/// Dimmer.
void wsmod_overcast_backdrop(float colors[WSMOD_SKY_LIGHT_COLORS][WSMOD_SKY_LIGHT_STRIDE], const float clouds) {
    const float kept = left_of(BACKDROP_KEPT, clouds);
    pale_all(colors, clouds, kept, kept);
}

/// Next to nothing left.
void wsmod_overcast_sun(float color[WSMOD_SKY_LIGHT_COLORS], const float clouds) {
    pale(&color[0], &color[1], &color[2], PALER * clouds, left_of(SUN_KEPT, clouds));
}

/// Less still.
void wsmod_overcast_highlight(float color[WSMOD_SKY_LIGHT_COLORS], const float clouds) {
    pale(&color[0], &color[1], &color[2], PALER * clouds, left_of(HIGHLIGHT_KEPT, clouds));
}

/// Dimmer.
void wsmod_overcast_thing(float color[WSMOD_SKY_LIGHT_COLORS], const float clouds) {
    pale(&color[0], &color[1], &color[2], PALER * clouds, left_of(THING_KEPT, clouds));
}

/// Both nearer.
void wsmod_overcast_haze(float* start_m, float* end_m, const float clouds) {
    *start_m *= left_of(HAZE_START_KEPT, clouds);
    *end_m *= left_of(HAZE_END_KEPT, clouds);
}
