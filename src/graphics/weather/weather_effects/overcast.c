// overcast.c - see overcast.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "overcast.h"

#include "../../../platform/game/shading.h"

/// A share that goes by the weather, under a wholly gray sky.
typedef struct {
    float dry; ///< When it does not rain yet,
    float downpour; ///< and when it rains as hard as it can.
} Share;

/// What is left of each, 1 for all of it.
static constexpr Share LIGHT_KEPT = {0.92f, 0.68f}; ///< Of the sky's light on things.
static constexpr Share WAYS_KEPT = {0.5f, 0.3f}; ///< And of how much more of it comes from one side than from another.
static constexpr Share BACKDROP_KEPT = {0.9f, 0.62f};
static constexpr Share SUN_KEPT = {0.4f, 0.12f};
static constexpr Share HIGHLIGHT_KEPT = {0.25f, 0.06f};
static constexpr Share THING_KEPT = {0.88f, 0.56f};
static constexpr Share HAZE_START_KEPT = {0.8f, 0.45f};
static constexpr Share HAZE_END_KEPT = {0.9f, 0.62f};
/// How much of their color things and the sky keep.
static constexpr Share COLOR_KEPT = {0.5f, 0.25f};

/// What is left of something.
///
/// @param kept     What is left of it under a wholly gray sky.
/// @param weather  The weather.
/// @return The share, 1 under a clear sky.
static float left_of(const Share kept, const WSModWeather* weather) {
    const float when_gray = kept.dry + (kept.downpour - kept.dry) * weather->rain;
    return 1.0f + (when_gray - 1.0f) * weather->clouds;
}

/// Pales and dims a color.
///
/// @param red     Its red; changed, as are the next two.
/// @param green   Its green.
/// @param blue    Its blue.
/// @param color   How much of the color stays, 0 to 1. The brightness does.
/// @param kept    How much of the brightness stays.
static void pale(float* red, float* green, float* blue, const float color, const float kept) {
    const float gray = *red * WSMOD_EYE_RED + *green * WSMOD_EYE_GREEN + *blue * WSMOD_EYE_BLUE;
    const float lost = 1.0f - color; // this way around a color of which all stays is exactly as it was
    *red = (*red + (gray - *red) * lost) * kept;
    *green = (*green + (gray - *green) * lost) * kept;
    *blue = (*blue + (gray - *blue) * lost) * kept;
}

/// The same for each of a light's nine numbers.
///
/// @param light      The light; changed.
/// @param weather    The weather.
/// @param kept       What is left of the light on average.
/// @param ways_kept  What is left of the other numbers.
static void pale_all(float light[WSMOD_SKY_LIGHT_COLORS][WSMOD_SKY_LIGHT_STRIDE], const WSModWeather* weather,
                     const float kept, const float ways_kept) {
    static constexpr size_t NUMBERS = 9;
    const float color = left_of(COLOR_KEPT, weather);
    for (size_t i = 0; i < NUMBERS; i++) {
        pale(&light[0][i], &light[1][i], &light[2][i], color, i == 0 ? kept : ways_kept);
    }
}

/// Dimmer, and more alike from all sides.
void wsmod_overcast_light(float light[WSMOD_SKY_LIGHT_COLORS][WSMOD_SKY_LIGHT_STRIDE],
                          const WSModWeather* weather) {
    const float kept = left_of(LIGHT_KEPT, weather);
    pale_all(light, weather, kept, kept * left_of(WAYS_KEPT, weather));
}

/// Dimmer.
void wsmod_overcast_backdrop(float colors[WSMOD_SKY_LIGHT_COLORS][WSMOD_SKY_LIGHT_STRIDE],
                             const WSModWeather* weather) {
    const float kept = left_of(BACKDROP_KEPT, weather);
    pale_all(colors, weather, kept, kept);
}

/// Next to nothing left.
void wsmod_overcast_sun(float color[WSMOD_SKY_LIGHT_COLORS], const WSModWeather* weather) {
    pale(&color[0], &color[1], &color[2], left_of(COLOR_KEPT, weather), left_of(SUN_KEPT, weather));
}

/// Less still.
void wsmod_overcast_highlight(float color[WSMOD_SKY_LIGHT_COLORS], const WSModWeather* weather) {
    pale(&color[0], &color[1], &color[2], left_of(COLOR_KEPT, weather), left_of(HIGHLIGHT_KEPT, weather));
}

/// Dimmer.
void wsmod_overcast_thing(float color[WSMOD_SKY_LIGHT_COLORS], const WSModWeather* weather) {
    pale(&color[0], &color[1], &color[2], left_of(COLOR_KEPT, weather), left_of(THING_KEPT, weather));
}

/// Both nearer.
void wsmod_overcast_haze(float* start_m, float* end_m, const WSModWeather* weather) {
    *start_m *= left_of(HAZE_START_KEPT, weather);
    *end_m *= left_of(HAZE_END_KEPT, weather);
}
