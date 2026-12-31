// test_weather_state.c - host unit tests of `weather`'s `weather_state`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/weather/zone_forecast/weather_state.h"

#include <math.h>

static constexpr float FRAME = 0.01f; ///< Seconds.
static constexpr float CLOSE = 1e-3f;
static const WSModWeatherWish RAIN = {.to = {.clouds = 1.0f, .rain = 0.8f}, .seconds = 10.0f};
static const WSModWeatherWish FINE = {.to = {.clouds = 0.0f, .rain = 0.0f}, .seconds = 10.0f};

/// The weather there is.
///
/// @return It.
static WSModWeather now() {
    return wsmod_weather_now(WSMOD_WEATHER_GALERAS);
}

/// Has a source say something.
///
/// @param source  Which.
/// @param wish    What, or nullptr.
static void say(const WSModWeatherSource source, const WSModWeatherWish* wish) {
    wsmod_weather_wish(source, WSMOD_WEATHER_GALERAS, wish);
}

/// Lets time pass, and checks in each frame that nothing jumps and that it never rains out of a clear sky.
///
/// @param seconds  How much.
static void pass(const float seconds) {
    const int frames = (int)lroundf(seconds / FRAME);
    for (int i = 0; i < frames; i++) {
        const WSModWeather before = now();
        wsmod_weather_step(FRAME);
        CHECK(near(now().clouds, before.clouds, 0.03f));
        CHECK(near(now().rain, before.rain, 0.03f));
        CHECK(now().clouds >= now().rain);
    }
}

/// Ends all wishes and lets it clear up.
static void clear_all() {
    for (WSModWeatherSource source = 0; source < WSMOD_WEATHER_SOURCES; source++) {
        say(source, nullptr);
    }
    pass(30.0f);
    CHECK(now().clouds == 0.0f && now().rain == 0.0f);
}

/// Clouds come first, then the rain; the rain goes first, then the clouds.
static void test_comes_and_goes() {
    say(WSMOD_WEATHER_BY_FILE, &RAIN);
    pass(3.0f);
    CHECK(now().clouds > 0.3f && now().rain == 0.0f);
    pass(7.1f);
    CHECK(now().clouds == 1.0f && now().rain == 0.8f);
    say(WSMOD_WEATHER_BY_FILE, nullptr); // as slowly as it came
    pass(3.0f);
    CHECK(now().rain < 0.6f && now().clouds == 1.0f);
    pass(4.0f);
    CHECK(now().rain == 0.0f && now().clouds > 0.1f);
    pass(3.1f);
    CHECK(now().clouds == 0.0f);
}

/// Turned around half way, it goes on from there.
static void test_turned_around() {
    say(WSMOD_WEATHER_BY_FILE, &RAIN);
    pass(5.0f);
    const WSModWeather half = now();
    CHECK(half.rain > 0.0f && half.rain < 0.8f);
    say(WSMOD_WEATHER_BY_FILE, &FINE);
    CHECK(near(now().rain, half.rain, CLOSE) && near(now().clouds, half.clouds, CLOSE));
    clear_all();
}

/// Said again and again, as a server might, it still gets there.
static void test_said_again() {
    for (int i = 0; i < 11; i++) {
        say(WSMOD_WEATHER_BY_SERVER, &RAIN);
        pass(1.0f);
    }
    CHECK(now().rain == 0.8f);
    clear_all();
}

/// The higher source counts; without it the lower one does.
static void test_sources() {
    say(WSMOD_WEATHER_BY_TIMETABLE, &RAIN);
    pass(11.0f);
    say(WSMOD_WEATHER_BY_SERVER, &FINE);
    pass(11.0f);
    CHECK(now().rain == 0.0f);
    const WSModWeatherWish drizzle = {.to = {.clouds = 1.0f, .rain = 0.2f}, .seconds = 1.0f};
    say(WSMOD_WEATHER_BY_TIMETABLE, &drizzle); // it has no say now
    pass(2.0f);
    CHECK(now().rain == 0.0f);
    say(WSMOD_WEATHER_BY_SERVER, nullptr);
    pass(2.0f);
    CHECK(now().rain == 0.2f);
    clear_all();
}

/// In no time it is there at once, as for one who comes into the rain.
static void test_at_once() {
    const WSModWeatherWish there = {.to = {.clouds = 1.0f, .rain = 1.0f}, .seconds = 0.0f};
    say(WSMOD_WEATHER_BY_SERVER, &there);
    CHECK(now().rain == 1.0f && now().clouds == 1.0f);
    say(WSMOD_WEATHER_BY_SERVER, &FINE);
    clear_all();
}

/// Numbers that make no sense are put right.
static void test_senseless() {
    const WSModWeatherWish wild = {.to = {.clouds = NAN, .rain = 7.0f}, .seconds = -3.0f};
    say(WSMOD_WEATHER_BY_SERVER, &wild);
    CHECK(now().rain == 1.0f && now().clouds == 1.0f);
    const WSModWeatherWish endless = {.to = {.clouds = 0.0f, .rain = NAN}, .seconds = NAN};
    say(WSMOD_WEATHER_BY_SERVER, &endless);
    CHECK(now().rain == 0.0f && now().clouds == 0.0f);
    wsmod_weather_step(NAN);
    wsmod_weather_step(-1.0f);
    CHECK(now().rain == 0.0f);
    wsmod_weather_wish(WSMOD_WEATHER_BY_SERVER, WSMOD_WEATHER_NOWHERE, &RAIN);
    CHECK(wsmod_weather_now(WSMOD_WEATHER_NOWHERE).clouds == 0.0f);
}

/// Runs all of them.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_comes_and_goes();
    test_turned_around();
    test_said_again();
    test_sources();
    test_at_once();
    test_senseless();
    return check_report();
}
