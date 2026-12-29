// test_script_checks.c - test of `script_checks` as a whole, on stand-ins for the game's script states and its check
//
// A Windows program, run under Wine by run_wine_test.sh. A piece of memory stands in for the game's image, and the
// code there that sets a script state up is run as the feature leaves it. The scripts are written in C: each calls
// instruction() where Lua would run one, which calls the check as Lua's interpreter does. An error leaves the check by
// a jump (longjmp) through the feature's function, as Lua's does. Time is counted in instructions.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/script_checks/script_checks.h"
#include "platform/game/image.h"
#include "platform/hook.h"
#include "platform/log.h"
#include "platform/memory.h"

#include <windows.h>

#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/// Where the feature looks in the game (build 16042).
static constexpr uint32_t SET_CALL_RVA = 0xf1aef;
static constexpr uint32_t CHECK_RVA = 0xf45f0;
static constexpr size_t IMAGE_SIZE = 0xf5000;

/// The game's code that sets a script state up, as a function: given the state and the check.
static const uint8_t SET_UP_START[] = {
        0x53, // push rbx
        0x48, 0x89, 0xcb, // mov rbx, rcx
        0x48, 0x89, 0xd1, // mov rcx, rdx
    };
static const uint8_t SET_UP_CODE[] = {
        0xb8, 0x04, 0x00, 0x00, 0x00, 0x48, 0x85, 0xc9, 0x75, 0x04, 0x33, 0xc0, 0x8b, 0xc8, 0x88, 0x43, 0x64, 0x48,
        0x89, 0x4b, 0x70, 0xc7, 0x43, 0x68, 0x64, 0x00, 0x00, 0x00, 0xc7, 0x43, 0x6c, 0x64, 0x00, 0x00, 0x00,
    };
static const uint8_t SET_UP_END[] = {0x5b, 0xc3}; // pop rbx; ret

/// The start of the check. Its third instruction holds the event it wants.
static const uint8_t CHECK_CODE[] = {0x40, 0x57, 0x48, 0x83, 0xec, 0x40, 0x83, 0x3a, 0x02};
static constexpr size_t EVENT_OFFSET = 8;

/// Lua's numbers.
enum { MASK_LINE = 4, MASK_COUNT = 8, EVENT_COUNT = 3 };

/// How many instructions a handler may run, and after how many more the test gives a script up as never stopped.
static constexpr uint64_t LIMIT = 1000000;
static constexpr uint64_t GIVE_UP = LIMIT * 10;
static constexpr uint32_t EVERY = 10000; ///< What the feature is to set.

/// A script state, as far as the game's code writes it.
typedef struct {
    uint8_t unused[0x64];
    uint8_t mask;
    int32_t every;
    int32_t left;
    void* check;
} State;

static_assert(offsetof(State, every) == 0x68 && offsetof(State, left) == 0x6c && offsetof(State, check) == 0x70);

typedef void SetUp(State* state, void* check);
typedef void Check(State* state, const int32_t* event);
typedef void Script();

static uint8_t* g_image;
static bool g_known_build;
static bool g_hook_works = true;
static char g_log[2048]; ///< Every line so far.
static Check* g_detour; ///< What the feature hooked the check with.

static State g_state;
static uint64_t g_ran; ///< Instructions since the handler was started.
static uint32_t g_looks; ///< Calls of the check since.
static jmp_buf* g_catch; ///< Where an error goes: the innermost pcall, or the game's own around the handler.
static jmp_buf g_given_up;

// the game

/// The rest of FUN_1400f45f0: an error if the handler has run for too long.
static void game_check([[maybe_unused]] State* state, const int32_t* event) {
    if (*event != g_image[CHECK_RVA + EVENT_OFFSET]) {
        return;
    }
    g_looks++;
    if (g_ran > LIMIT) {
        longjmp(*g_catch, 1);
    }
}

/// Runs one instruction of a script: what Lua's interpreter does before each (only the count, not the lines).
static void instruction() {
    g_ran++;
    if (g_ran > GIVE_UP) {
        longjmp(g_given_up, 1);
    }
    if ((g_state.mask & MASK_COUNT) == 0) {
        return;
    }
    g_state.left--;
    if (g_state.left != 0) {
        return;
    }
    g_state.left = g_state.every;
    const int32_t event = EVENT_COUNT;
    CHECK(g_state.check == g_image + CHECK_RVA);
    (g_detour != nullptr ? g_detour : game_check)(&g_state, &event);
}

/// Runs a function of a script as Lua's pcall does: an error in it ends it and no more.
///
/// @param function  It.
/// @return False if an error ended it.
static bool protected_call(Script* function) {
    jmp_buf* const outer = g_catch;
    jmp_buf here;
    if (setjmp(here) != 0) {
        g_catch = outer;
        return false;
    }
    g_catch = &here;
    function();
    g_catch = outer;
    return true;
}

typedef enum { FINISHED, STOPPED, NEVER_STOPPED } Outcome;

/// Runs a script as a handler of its own.
///
/// @param script  It.
/// @return How it ended.
static Outcome run(Script* script) {
    g_ran = 0;
    g_looks = 0;
    if (setjmp(g_given_up) != 0) {
        g_catch = nullptr;
        return NEVER_STOPPED;
    }
    return protected_call(script) ? FINISHED : STOPPED;
}

// the platform

/// Keeps the line.
void wsmod_log(const char* format, ...) {
    const size_t used = strlen(g_log);
    va_list arguments;
    va_start(arguments, format);
    (void)vsnprintf(g_log + used, sizeof g_log - used, format, arguments);
    va_end(arguments);
}

/// Where in the stand-in for the game's image.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, const size_t length) {
    return rva + length <= IMAGE_SIZE ? g_image + rva : nullptr;
}

/// Compares, unless the test says it is another build.
bool wsmod_game_image_matches(const uint32_t rva, const void* bytes, const size_t size) {
    return g_known_build && memcmp(g_image + rva, bytes, size) == 0;
}

/// Writes into the stand-in.
bool wsmod_memory_write_code(void* destination, const uint8_t* source, const size_t length) {
    memcpy(destination, source, length);
    return true;
}

/// Keeps the detour, if the test lets it.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    CHECK(rva == CHECK_RVA);
    if (!g_hook_works) {
        return false;
    }
    g_detour = (Check*)detour;
    *original = (void*)game_check;
    return true;
}

// the scripts

/// Some instructions.
///
/// @param count  How many.
static void work(const uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        instruction();
    }
}

/// Ends just before its time is up.
static void honest() {
    work(LIMIT - 1);
}

/// Never ends.
static void endless() {
    for (;;) {
        instruction();
    }
}

static uint32_t g_length; ///< Of what repeats() calls.

/// Some work.
static void piece() {
    work(g_length);
}

/// Never ends, and catches the errors of all but two of the instructions it runs again and again.
static void repeats() {
    for (;;) {
        instruction();
        (void)protected_call(piece);
        instruction();
    }
}

/// Never ends, for each of the calls in it does not.
static void retries() {
    for (;;) {
        instruction();
        (void)protected_call(endless);
    }
}

/// The same, with one more pcall around it.
static void retries_twice() {
    for (;;) {
        instruction();
        (void)protected_call(retries);
    }
}

// the tests

/// Another build of the game, or a hook that fails: nothing is changed.
static void test_nothing_changed() {
    g_known_build = false;
    wsmod_script_checks_feature.apply(nullptr);
    CHECK(strstr(g_log, "not the build this knows, nothing changed") != nullptr);
    g_known_build = true;
    g_hook_works = false;
    wsmod_script_checks_feature.apply(nullptr);
    CHECK(strstr(g_log, "hooking the check failed, nothing changed") != nullptr);
    g_hook_works = true;
    CHECK(g_detour == nullptr);
    CHECK(memcmp(g_image + SET_CALL_RVA, SET_UP_CODE, sizeof SET_UP_CODE) == 0);
    CHECK(memcmp(g_image + CHECK_RVA, CHECK_CODE, sizeof CHECK_CODE) == 0);
}

/// What the game's code gives a new state.
static void test_set_up() {
    SetUp* const set_up = (SetUp*)(void*)(g_image + SET_CALL_RVA - sizeof SET_UP_START);
    set_up(&g_state, g_image + CHECK_RVA);
    CHECK(g_state.mask == MASK_LINE && g_state.every == 100);
    wsmod_script_checks_feature.apply(nullptr);
    CHECK(g_detour != nullptr);
    set_up(&g_state, g_image + CHECK_RVA);
    CHECK(g_state.mask == MASK_COUNT);
    CHECK(g_state.every == EVERY && g_state.left == EVERY);
    CHECK(g_state.check == g_image + CHECK_RVA);
}

/// A script that is in time is left alone, and looked at no more often than was asked for.
static void test_honest() {
    CHECK(run(honest) == FINISHED);
    CHECK(g_looks == (LIMIT - 1) / EVERY);
}

/// One that hangs is stopped soon after its time, whatever it catches; the next is looked at as seldom as before.
static void test_hanging() {
    Script* const scripts[] = {endless, retries, retries_twice};
    for (size_t i = 0; i < sizeof scripts / sizeof scripts[0]; i++) {
        CHECK(run(scripts[i]) == STOPPED);
        CHECK(g_ran <= LIMIT + EVERY + 10);
        CHECK(run(honest) == FINISHED);
        CHECK(g_looks <= LIMIT / EVERY + 1);
    }
    for (g_length = 1; g_length <= 3 * EVERY; g_length += 997) {
        CHECK(run(repeats) == STOPPED);
        CHECK(g_ran <= LIMIT + EVERY + 10);
    }
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_image = VirtualAlloc(nullptr, IMAGE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    CHECK(g_image != nullptr);
    uint8_t* const set_up = g_image + SET_CALL_RVA;
    memcpy(set_up - sizeof SET_UP_START, SET_UP_START, sizeof SET_UP_START);
    memcpy(set_up, SET_UP_CODE, sizeof SET_UP_CODE);
    memcpy(set_up + sizeof SET_UP_CODE, SET_UP_END, sizeof SET_UP_END);
    memcpy(g_image + CHECK_RVA, CHECK_CODE, sizeof CHECK_CODE);
    test_nothing_changed();
    test_set_up();
    test_honest();
    test_hanging();
    return check_report();
}
