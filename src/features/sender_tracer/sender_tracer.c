// sender_tracer.c - hooks the game's two senders and logs each message with where it came from
//
// The detours write the log line, then pass straight through to the game, so nothing about the game changes. Each
// sender is hooked only if its first bytes are the ones this build is known to have.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sender_tracer.h"

#include "options.h"

#include "../../platform/game_image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/stack_trace.h"
#include "../../utils/byte_pattern.h"

#include <stdint.h>
#include <stdio.h>

// RVAs from the decompilation of the 2018 client (build 16042), each with the bytes expected at its start. Both
// functions take (game, message number, message) and encode the message for the server; the second is a sibling
// used for another connection state.
static constexpr uint32_t SEND_MESSAGE_RVA = 0x3f4900;
#define SEND_MESSAGE_PROLOGUE "48 89 5C 24 18 55 48 8B EC 48 83 EC 70 48 83 B9"
static constexpr uint32_t SEND_MESSAGE_ALT_RVA = 0x3f4740;
#define SEND_MESSAGE_ALT_PROLOGUE "48 89 5C 24 18 55 48 8B EC 48 83 EC 70 48 83 B9"

/// The game's two message senders (they have the same form): send `message`, numbered `message_id`, to the server.
typedef void SendGameMessage(int64_t game, uint32_t message_id, void* message);

// declared through the type, so the compiler checks that each detour matches the game's function
static SendGameMessage send_detour;
static SendGameMessage send_alt_detour;

static SendGameMessage* g_real_send;
static SendGameMessage* g_real_send_alt;
static bool g_log_stack;

/// Writes the log line for one message about to be sent.
///
/// @param sender      Which of the two senders it is, for the log.
/// @param message_id  The message's number.
/// @param caller      The address in the game's code the sender was called from.
static void log_send(const char* sender, const uint32_t message_id, const void* caller) {
    char reason[96];
    if (wsmod_game_image_contains(caller)) {
        snprintf(reason, sizeof reason, "sender_tracer: message 0x%04x sent (%s) from rva 0x%llx",
                 (unsigned)message_id, sender, (unsigned long long)((uintptr_t)caller - wsmod_game_image_base()));
    }
    else {
        snprintf(reason, sizeof reason, "sender_tracer: message 0x%04x sent (%s) from outside the game's code",
                 (unsigned)message_id, sender);
    }
    if (g_log_stack) {
        wsmod_stack_log_current_thread(reason);
    }
    else {
        wsmod_log("%s", reason);
    }
}

/// Replacement for the main sender: logs the message, then sends it as usual.
///
/// @param game        The game object, passed through.
/// @param message_id  The message's number.
/// @param message     The message to send, passed through.
static void send_detour(const int64_t game, const uint32_t message_id, void* message) {
    log_send("main", message_id, __builtin_return_address(0));
    g_real_send(game, message_id, message);
}

/// Replacement for the second sender: logs the message, then sends it as usual.
///
/// @param game        The game object, passed through.
/// @param message_id  The message's number.
/// @param message     The message to send, passed through.
static void send_alt_detour(const int64_t game, const uint32_t message_id, void* message) {
    log_send("alt", message_id, __builtin_return_address(0));
    g_real_send_alt(game, message_id, message);
}

/// Checks that the game's code at an RVA starts with the bytes this build is known to have there.
///
/// @param rva       The function's RVA.
/// @param prologue  The bytes expected at its start, as a byte pattern.
/// @return True if the code is the expected one.
static bool prologue_matches(const uint32_t rva, const char* prologue) {
    WSModBytePattern expected;
    const void* actual = wsmod_game_image_rva_to_ptr(rva, WSMOD_MAX_PATTERN_BYTES);
    return actual && wsmod_byte_pattern_parse(prologue, &expected) && wsmod_byte_pattern_match(&expected, actual);
}

/// Reads the settings and hooks the two senders. If either is not where this build has it, nothing is hooked, so the
/// log is never an incomplete list of what the game sent.
///
/// @param settings  The [sender_tracer] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    WSModSenderTracerOptions options;
    char error[160];
    if (!wsmod_sender_tracer_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("sender_tracer: [sender_tracer] rejected, nothing changed (%s)", error);
        return;
    }
    if (!prologue_matches(SEND_MESSAGE_RVA, SEND_MESSAGE_PROLOGUE) ||
        !prologue_matches(SEND_MESSAGE_ALT_RVA, SEND_MESSAGE_ALT_PROLOGUE)) {
        wsmod_log("sender_tracer: a sender is not where this build expects, nothing hooked");
        return;
    }
    g_log_stack = options.stack;
    if (!wsmod_hook_install(SEND_MESSAGE_RVA, (void*)send_detour, (void**)&g_real_send) ||
        !wsmod_hook_install(SEND_MESSAGE_ALT_RVA, (void*)send_alt_detour, (void**)&g_real_send_alt)) {
        wsmod_log("sender_tracer: hooking failed, messages will not be traced");
        return;
    }
    wsmod_log("sender_tracer: logging each message the game sends%s", options.stack ? " with its call stack" : "");
}

const WSModFeature wsmod_sender_tracer_feature = {
        .name = "sender_tracer",
        .enabled_by_default = false,
        .description = WSMOD_SENDER_TRACER_DESCRIPTION,
        .default_settings = WSMOD_SENDER_TRACER_DEFAULT_SETTINGS,
        .keys = WSMOD_SENDER_TRACER_KEYS,
        .apply = apply,
    };
