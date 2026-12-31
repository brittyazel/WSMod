// test_regions.c - host unit tests of `weather`'s `regions`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/weather/zone_forecast/regions.h"

/// A sky belongs to the zone its name starts with.
static void test_region() {
    CHECK(wsmod_weather_region_of("sky\\galeras_main_007.sky") == WSMOD_WEATHER_GALERAS);
    CHECK(wsmod_weather_region_of("galeras_main05.sky") == WSMOD_WEATHER_GALERAS);
    CHECK(wsmod_weather_region_of("sky\\algoroc_main7.sky") == WSMOD_WEATHER_NOWHERE);
    CHECK(wsmod_weather_region_of("sky\\housing_exterior_galeras.sky") == WSMOD_WEATHER_NOWHERE);
    CHECK(wsmod_weather_region_of("") == WSMOD_WEATHER_NOWHERE);
}

/// Rain, snow, and storms are weather; what drifts in the air on a fine day is not.
static void test_own() {
    CHECK(wsmod_weather_is_own("art\\fx\\model\\particulates\\rain_heavydown_blu\\rain_heavydown_blu.m3"));
    CHECK(wsmod_weather_is_own("sandstorm_mediumdirectional_ylw.m3"));
    CHECK(!wsmod_weather_is_own("art\\fx\\model\\particulates\\hay_lightdirectional_ylw.m3"));
    CHECK(!wsmod_weather_is_own("art\\rain_props\\pollen_heavydown_wte.m3"));
    CHECK(!wsmod_weather_is_own(""));
}

/// Runs all of them.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_region();
    test_own();
    return check_report();
}
