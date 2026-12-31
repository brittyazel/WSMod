// regions - where weather may fall, and which places have their own. Pure C (host-testable).
//
// A region is what weather is decided for: whoever says the weather, says it for a region. The game has no such thing;
// a place belongs to one by the name of its sky's file, which starts with the zone's. Going by the sky has the game mix
// the weather of two regions at the border, as it mixes their skies. A zone that has no row here has no weather.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_WEATHER_REGIONS_H
#define WSMOD_WEATHER_REGIONS_H

/// The regions. (A trial so far: Galeras alone.)
typedef enum {
    WSMOD_WEATHER_GALERAS,
    WSMOD_WEATHER_REGIONS, ///< How many there are.
    WSMOD_WEATHER_NOWHERE = WSMOD_WEATHER_REGIONS, ///< Not in any.
} WSModWeatherRegion;

/// Call to learn which region a sky is of.
///
/// @param sky_path  The path of the sky's file, in lower case, as "sky\galeras_main_007.sky".
/// @return It, or WSMOD_WEATHER_NOWHERE.
[[nodiscard]] WSModWeatherRegion wsmod_weather_region_of(const char* sky_path);

/// Call for each thing that falls from a sky by the game's own making, to learn whether it is weather: a place with
/// rain, snow, or a storm of its own is left as it was made. Hay, pollen, and dust in the air are not.
///
/// @param model_path  The path of its model's file, in lower case.
/// @return True if it is.
[[nodiscard]] bool wsmod_weather_is_own(const char* model_path);

#endif
