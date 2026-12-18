// game_messages.c - the hook on the game's message handler
//
// The detour calls each observer's `before`, lets the game handle the message, then calls each `after`. It also
// remembers the game object and the int argument of the latest call, which delivering a message of our own needs.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "game_messages.h"

#include "game_image.h"
#include "hook.h"
#include "log.h"
#include "../utils/byte_pattern.h"

#include <stdatomic.h>
#include <string.h>

// RVA from the decompilation of the 2018 client (build 16042), with the bytes expected at its start
static constexpr uint32_t HANDLE_MESSAGE_RVA = 0x3ec6a0;
#define HANDLE_MESSAGE_PROLOGUE "48 89 5C 24 18 48 89 74 24 20 55 57 41 57 48 8D"

/// The game's message handler: handles the decoded `message`, numbered `message_id`, for the game object.
typedef uint64_t HandleMessage(void* game, int unused, uint32_t message_id, void* message);

// declared through the type, so the compiler checks that the detour matches the game's function
static HandleMessage handle_message_detour;

static HandleMessage* g_real_handle_message;
static WSModMessageObserver g_observers[WSMOD_MAX_MESSAGE_OBSERVERS];
static size_t g_observer_count;
static bool g_installed;
static _Atomic(void*) g_game; // the game object of the latest message, or nullptr before the first
static _Atomic int g_unused_argument; // the int the game passed with it

/// Replacement for the game's message handler: runs the observers around the game's own handling.
///
/// @param game        The game object.
/// @param unused      Passed through.
/// @param message_id  The message's number.
/// @param message     The decoded message, passed through.
/// @return The game's own result.
static uint64_t handle_message_detour(void* game, const int unused, const uint32_t message_id, void* message) {
    uint64_t tokens[WSMOD_MAX_MESSAGE_OBSERVERS] = {};
    atomic_store(&g_game, game);
    atomic_store(&g_unused_argument, unused);
    for (size_t i = 0; i < g_observer_count; i++) {
        if (g_observers[i].before) {
            tokens[i] = g_observers[i].before(g_observers[i].context, message_id, message);
        }
    }
    const uint64_t result = g_real_handle_message(game, unused, message_id, message);
    for (size_t i = g_observer_count; i-- > 0;) {
        if (g_observers[i].after) {
            g_observers[i].after(g_observers[i].context, tokens[i], message_id, message);
        }
    }
    return result;
}

/// Checks the game's code and installs the hook, once.
///
/// @return True if the hook is in place.
static bool install_hook() {
    if (g_installed) {
        return true;
    }
    WSModBytePattern expected;
    const void* actual = wsmod_game_image_rva_to_ptr(HANDLE_MESSAGE_RVA, WSMOD_MAX_PATTERN_BYTES);
    if (!actual || !wsmod_byte_pattern_parse(HANDLE_MESSAGE_PROLOGUE, &expected) ||
        !wsmod_byte_pattern_match(&expected, actual)) {
        wsmod_log("game_messages: the message handler is not where this build expects, nothing hooked");
        return false;
    }
    if (!wsmod_hook_install(HANDLE_MESSAGE_RVA, (void*)handle_message_detour, (void**)&g_real_handle_message)) {
        wsmod_log("game_messages: hooking the message handler failed");
        return false;
    }
    g_installed = true;
    return true;
}

/// Adds the observer to the list and installs the hook if this is the first.
bool wsmod_game_messages_observe(const WSModMessageObserver* observer) {
    if (g_observer_count >= WSMOD_MAX_MESSAGE_OBSERVERS) {
        wsmod_log("game_messages: too many observers");
        return false;
    }
    if (!install_hook()) {
        return false;
    }
    g_observers[g_observer_count++] = *observer;
    return true;
}

/// Calls the detour, so that observers see the delivered message too.
bool wsmod_game_messages_deliver(const uint32_t id, void* message, uint64_t* result) {
    void* game = atomic_load(&g_game);
    if (!g_installed || !game) {
        return false;
    }
    const uint64_t value = handle_message_detour(game, atomic_load(&g_unused_argument), id, message);
    if (result) {
        *result = value;
    }
    return true;
}
