// test_left_loads.c - host unit tests of `parallel_draws`' `left_loads`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#define _POSIX_C_SOURCE 200809L // pthread_barrier_t

#include "support/check.h"
#include "performance/parallel_draws/left_loads.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static constexpr size_t RESOURCES = 2 * WSMOD_LEFT_LOADS_SLOTS;
alignas(16) static uint8_t g_memory[RESOURCES][16]; // stand-ins for the game's resources: only their addresses count
static WSModLeftLoads g_loads;
static size_t g_taken[RESOURCES]; // how often each was handed to note_taken
static size_t g_taken_count;
static bool g_kinds_right;

/// Counts a resource taken from the set, and checks that it comes with its kind (its number modulo 7).
///
/// @param resource  The resource.
/// @param kind      What was kept with it.
static void note_taken(void* resource, const size_t kind) {
    const size_t index = (size_t)((uint8_t*)resource - g_memory[0]) / sizeof g_memory[0];
    g_taken[index]++;
    g_taken_count++;
    g_kinds_right = g_kinds_right && kind == index % 7;
}

/// Empties the set through note_taken, its counts started again.
static void take() {
    memset(g_taken, 0, sizeof g_taken);
    g_taken_count = 0;
    g_kinds_right = true;
    wsmod_left_loads_take(&g_loads, note_taken);
}

/// A resource left many times is in the set once, and the set is empty after it was taken.
static void test_once() {
    CHECK(wsmod_left_loads_add(&g_loads, g_memory[3], 3) == WSMOD_LEFT_LOAD_ADDED);
    CHECK(wsmod_left_loads_add(&g_loads, g_memory[10], 3) == WSMOD_LEFT_LOAD_ADDED);
    for (int i = 0; i < 2000; i++) {
        CHECK(wsmod_left_loads_add(&g_loads, g_memory[3], 3) == WSMOD_LEFT_LOAD_REPEATED);
    }
    take();
    CHECK(g_taken_count == 2 && g_taken[3] == 1 && g_taken[10] == 1 && g_kinds_right);
    take();
    CHECK(g_taken_count == 0);
    CHECK(wsmod_left_loads_add(&g_loads, g_memory[3], 3) == WSMOD_LEFT_LOAD_ADDED);
    take();
}

/// It takes WSMOD_LEFT_LOADS_MOST and says so of the next, while those it holds are still known.
static void test_full() {
    for (size_t i = 0; i < WSMOD_LEFT_LOADS_MOST; i++) {
        CHECK(wsmod_left_loads_add(&g_loads, g_memory[i], i % 7) == WSMOD_LEFT_LOAD_ADDED);
    }
    CHECK(wsmod_left_loads_add(&g_loads, g_memory[WSMOD_LEFT_LOADS_MOST], 0) == WSMOD_LEFT_LOAD_NO_ROOM);
    CHECK(wsmod_left_loads_add(&g_loads, g_memory[0], 0) == WSMOD_LEFT_LOAD_REPEATED);
    take();
    CHECK(g_taken_count == WSMOD_LEFT_LOADS_MOST && g_kinds_right);
}

static constexpr size_t THREADS = 4;
static constexpr size_t SHARED = 64; // resources every thread adds
static constexpr size_t ROUNDS = 4000; // each with an empty set, as only the first to add a resource can clash
static atomic_size_t g_added;
static pthread_barrier_t g_round_begins;
static pthread_barrier_t g_round_ends;

/// In each round, adds the same resources in the same order as every other thread, all from the same moment on.
///
/// @param unused  Unused.
/// @return nullptr.
static void* add_shared([[maybe_unused]] void* unused) {
    for (size_t round = 0; round < ROUNDS; round++) {
        pthread_barrier_wait(&g_round_begins);
        for (size_t i = 0; i < SHARED; i++) {
            if (wsmod_left_loads_add(&g_loads, g_memory[i], i % 7) == WSMOD_LEFT_LOAD_ADDED) {
                atomic_fetch_add(&g_added, 1);
            }
        }
        pthread_barrier_wait(&g_round_ends);
    }
    return nullptr;
}

/// Threads that leave the same resources at once: each is added by one of them, and taken once.
static void test_threads() {
    pthread_barrier_init(&g_round_begins, nullptr, THREADS + 1);
    pthread_barrier_init(&g_round_ends, nullptr, THREADS + 1);
    pthread_t threads[THREADS];
    for (size_t i = 0; i < THREADS; i++) {
        if (pthread_create(&threads[i], nullptr, add_shared, nullptr) != 0) {
            CHECK(!"a thread could not be started");
            exit(check_report()); // the others would wait for it for ever
        }
    }
    size_t wrong_rounds = 0;
    for (size_t round = 0; round < ROUNDS; round++) {
        atomic_store(&g_added, 0);
        pthread_barrier_wait(&g_round_begins);
        pthread_barrier_wait(&g_round_ends);
        const size_t added = atomic_load(&g_added);
        take();
        if (added != SHARED || g_taken_count != SHARED || !g_kinds_right) {
            wrong_rounds++;
        }
    }
    CHECK(wrong_rounds == 0);
    for (size_t i = 0; i < THREADS; i++) {
        pthread_join(threads[i], nullptr);
    }
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_once();
    test_full();
    test_threads();
    return check_report();
}
