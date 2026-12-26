// loading_screen.c - see loading_screen.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "loading_screen.h"

#include "image.h"

#include "../clock.h"
#include "../hook.h"
#include "../log.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// FUN_1400344d0: the loading screen's step in each frame (slot 6 of C_140b55660), on the thread that renders. It loads
/// the world on, and goes over into it once all is there.
///
/// @param screen  The screen.
/// @param first   Handed on to the world's own step.
/// @param second  The same.
/// @return An HRESULT.
typedef uint64_t StepScreen(uint8_t* screen, float first, float second);
static constexpr uint32_t STEP_SCREEN_RVA = 0x344d0;
#define STEP_SCREEN_START "48 8B C4 53 55 41 54 48 83 EC 60 0F 29 70 C8 0F 29 78 B8 48 8B E9"

/// FUN_14001c520: tells how much is left of a time, which is what the screen asks of its least one.
static constexpr uint32_t TIME_LEFT_RVA = 0x1c520;
#define TIME_LEFT_START "40 53 48 83 EC 20 83 39 00 48 8B D9 7D 09 83 C8 FF"

/// What the times of the game's are counted from, in ticks.
static constexpr uint32_t FIRST_TICK_RVA = 0xc87988;

/// Whether a screen has gone over into the world (not 0), and its least time.
static constexpr size_t SCREEN_DONE = 0x50;
static constexpr size_t SCREEN_LEAST_TIME = 0x68;

/// A time of the game's.
typedef struct {
    uint32_t ms; ///< How long; 0: it is over.
    uint32_t unused;
    int64_t from; ///< In ticks.
} GameTime;
static_assert(sizeof(GameTime) == 16 && offsetof(GameTime, from) == 8);

/// How much longer the screen's time is made each frame.
static constexpr uint32_t MORE_MS = 1000;
/// A step that comes this long after the last is another screen's: it can have the same place in memory. While the
/// screen is kept only one that comes later than it could be kept for: a frame of a loading screen can take seconds.
static constexpr double SAME_SCREEN_MS = 2000.0;

static StepScreen step_screen_detour;
static StepScreen* g_real_step_screen;

/// A feature that is waited for.
typedef struct {
    const char* name;
    WSModStillLoading* still;
    bool loading; ///< As of the last frame.
} Waited;
static Waited g_waited[WSMOD_MOST_WAITED_FOR];
static size_t g_count;
static const int64_t* g_first_tick;

static const uint8_t* g_screen; ///< The one that was stepped last.
static double g_last_ms;
static bool g_waiting;
static bool g_over; ///< This one is not kept again.
static double g_since_ms; ///< When it was first kept.
static GameTime g_own; ///< The time it had.

/// Asks every feature: each may go on by being asked.
///
/// @return True if one is still loading.
static bool any_loading() {
    bool any = false;
    for (size_t i = 0; i < g_count; i++) {
        g_waited[i].loading = g_waited[i].still();
        any = any || g_waited[i].loading;
    }
    return any;
}

/// Whether the screen is to be kept in this frame.
///
/// @param screen  The screen.
/// @param now_ms  The time now.
/// @return True if so.
static bool keep(const uint8_t* screen, const double now_ms) {
    if (screen != g_screen || now_ms - g_last_ms > (g_waiting ? WSMOD_LONGEST_WAIT_MS : SAME_SCREEN_MS)) {
        g_screen = screen;
        g_waiting = false;
        g_over = false;
    }
    g_last_ms = now_ms;
    int32_t done;
    memcpy(&done, screen + SCREEN_DONE, sizeof done);
    if (done != 0 || g_over || !any_loading()) {
        return false;
    }
    return !g_waiting || now_ms - g_since_ms < WSMOD_LONGEST_WAIT_MS;
}

/// Logs that the screen is not kept any longer, and for what it was in vain.
///
/// @param seconds  How long it was kept.
static void say_end(const double seconds) {
    bool all = true;
    for (size_t i = 0; i < g_count; i++) {
        if (g_waited[i].loading) {
            all = false;
            wsmod_log("game/loading_screen: %s is not done after %.1f s: no longer waited for", g_waited[i].name,
                      seconds);
        }
    }
    if (all) {
        wsmod_log("game/loading_screen: everything the features load is there after %.1f s", seconds);
    }
}

/// Replacement for FUN_1400344d0 (see StepScreen): makes the screen's least time longer while a feature is loading.
///
/// @param screen  The screen.
/// @param first   As the game's.
/// @param second  As the game's.
/// @return What the game's returns.
static uint64_t step_screen_detour(uint8_t* screen, const float first, const float second) {
    const int64_t ticks = wsmod_clock_ticks();
    const double now_ms = wsmod_clock_ms(ticks);
    if (keep(screen, now_ms)) {
        if (!g_waiting) {
            g_waiting = true;
            g_since_ms = now_ms;
            memcpy(&g_own, screen + SCREEN_LEAST_TIME, sizeof g_own);
        }
        const GameTime longer = {.ms = MORE_MS, .from = ticks - *g_first_tick};
        memcpy(screen + SCREEN_LEAST_TIME, &longer, sizeof longer);
    }
    else if (g_waiting) {
        g_waiting = false;
        g_over = true;
        memcpy(screen + SCREEN_LEAST_TIME, &g_own, sizeof g_own);
        say_end((now_ms - g_since_ms) / 1000.0);
    }
    return g_real_step_screen(screen, first, second);
}

/// Checks the game's code and installs the hook, once.
///
/// @return True if the hook is in place.
static bool install_hook() {
    if (g_real_step_screen) {
        return true;
    }
    g_first_tick = wsmod_game_image_rva_to_ptr(FIRST_TICK_RVA, sizeof *g_first_tick);
    if (!g_first_tick || !wsmod_game_image_matches_pattern(STEP_SCREEN_RVA, STEP_SCREEN_START) ||
        !wsmod_game_image_matches_pattern(TIME_LEFT_RVA, TIME_LEFT_START)) {
        wsmod_log("game/loading_screen: the loading screen is not the build this knows: it does not wait");
        return false;
    }
    if (!wsmod_hook_install(STEP_SCREEN_RVA, (void*)step_screen_detour, (void**)&g_real_step_screen)) {
        wsmod_log("game/loading_screen: could not hook the loading screen: it does not wait");
        return false;
    }
    return true;
}

/// Keeps the function once the hook is in place: only during startup, before there is a loading screen.
bool wsmod_loading_screen_wait_for(const char* name, WSModStillLoading* still) {
    if (g_count == WSMOD_MOST_WAITED_FOR) {
        wsmod_log("game/loading_screen: too many features to wait for: not for %s", name);
        return false;
    }
    if (!install_hook()) {
        return false;
    }
    g_waited[g_count].name = name;
    g_waited[g_count].still = still;
    g_count++;
    return true;
}
