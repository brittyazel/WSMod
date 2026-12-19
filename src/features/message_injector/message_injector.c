// message_injector.c - capture a server message and deliver a copy of it to the game
//
// An observer of the game's message handler (platform/game_messages) does the work on the game's thread. Before the
// game handles the chosen message for the first time, a copy of its bytes is kept and written to the log, with a
// note of every word in it that looks like a pointer (a copy of such a message points at the original's data, which
// the game may have freed). With `deliver = yes`, after a later message has been handled and the delay has passed,
// the copy (with the patch applied) is handed to the game, the chosen number of times.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "message_injector.h"

#include "message_patch.h"
#include "options.h"
#include "../../platform/game_messages.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"

#include <windows.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static constexpr size_t LINE_BYTES = 16; // bytes per log line
static constexpr size_t PAGE_BYTES = 4096;

static uint32_t g_id;
static size_t g_size; // how many bytes to keep
static bool g_deliver;
static uint64_t g_delay_ms;
static uint32_t g_count;
static WSModMessagePatch g_patch;

static alignas(16) uint8_t g_copy[WSMOD_MESSAGE_INJECTOR_MAX_SIZE]; // the captured message
static size_t g_copy_size; // bytes actually captured, 0 until then
static uint64_t g_captured_at; // GetTickCount64 when the copy was made
static uint32_t g_delivered; // copies handed to the game so far
static bool g_delivering; // true while a delivered copy is being handled, so it is not captured again

/// Copies bytes out of the game's memory in chunks that stay inside one page, as far as they read.
///
/// @param address  Where the message starts.
/// @param out      Receives the bytes.
/// @param size     How many bytes to try to copy.
/// @return How many were copied.
static size_t read_message(const uint64_t address, uint8_t* out, const size_t size) {
    size_t have = 0;
    while (have < size) {
        size_t chunk = PAGE_BYTES - ((address + have) % PAGE_BYTES);
        if (chunk > size - have) {
            chunk = size - have;
        }
        if (!wsmod_memory_read(address + have, out + have, chunk)) {
            break;
        }
        have += chunk;
    }
    return have;
}

/// Writes the captured bytes to the log as hex lines, and names each aligned word that points at readable memory.
///
/// @param id  The message's number, for the log lines.
static void log_copy(const uint32_t id) {
    for (size_t line = 0; line < g_copy_size; line += LINE_BYTES) {
        char text[LINE_BYTES * 3 + 1];
        size_t used = 0;
        for (size_t i = line; i < line + LINE_BYTES && i < g_copy_size; i++) {
            used += (size_t)snprintf(text + used, sizeof text - used, "%02x ", g_copy[i]);
        }
        wsmod_log("message_injector: 0x%04x +0x%03x %s", (unsigned)id, (unsigned)line, text);
    }
    size_t pointers = 0;
    for (size_t at = 0; at + sizeof(uint64_t) <= g_copy_size; at += sizeof(uint64_t)) {
        uint64_t word;
        uint8_t probe;
        memcpy(&word, g_copy + at, sizeof word);
        if (word >= 0x10000 && wsmod_memory_read(word, &probe, 1)) {
            wsmod_log("message_injector: 0x%04x word at +0x%03x looks like a pointer (0x%llx)", (unsigned)id,
                      (unsigned)at, (unsigned long long)word);
            pointers++;
        }
    }
    wsmod_log("message_injector: captured %zu bytes of message 0x%04x, %zu words look like pointers%s", g_copy_size,
              (unsigned)id, pointers, pointers ? " (a delivered copy would point at the original's data)" : "");
}

/// Runs before the game handles a message: keeps a copy of the chosen message the first time it passes.
///
/// @param context  Not used.
/// @param id       The message's number.
/// @param message  The decoded message.
/// @return 0.
static uint64_t message_started([[maybe_unused]] void* context, const uint32_t id, void* message) {
    if (id != g_id || g_copy_size != 0 || g_delivering) {
        return 0;
    }
    g_copy_size = read_message((uint64_t)(uintptr_t)message, g_copy, g_size);
    if (g_copy_size == 0) {
        wsmod_log("message_injector: message 0x%04x could not be read, nothing captured", (unsigned)id);
        return 0;
    }
    g_captured_at = GetTickCount64();
    log_copy(id);
    return 0;
}

/// Runs after the game has handled a message: when the delay has passed, hands the game the next patched copy. Doing
/// it here, on the game's thread between two of its own messages, is the same as the game getting one more message.
///
/// @param context  Not used.
/// @param token    Not used.
/// @param id       Not used.
/// @param message  Not used.
static void message_done([[maybe_unused]] void* context, [[maybe_unused]] const uint64_t token,
                         [[maybe_unused]] const uint32_t id, [[maybe_unused]] void* message) {
    if (!g_deliver || g_delivering || g_copy_size == 0 || g_delivered >= g_count ||
        GetTickCount64() - g_captured_at < g_delay_ms) {
        return;
    }
    alignas(16) uint8_t copy[WSMOD_MESSAGE_INJECTOR_MAX_SIZE];
    memcpy(copy, g_copy, g_copy_size);
    if (!wsmod_message_patch_apply(&g_patch, copy, g_copy_size)) {
        wsmod_log("message_injector: the patch writes past the %zu captured bytes, nothing delivered", g_copy_size);
        g_delivered = g_count; // would fail every time
        return;
    }
    g_delivered++;
    uint64_t result = 0;
    g_delivering = true;
    wsmod_log("message_injector: delivering message 0x%04x (%u of %u)", (unsigned)g_id, (unsigned)g_delivered,
              (unsigned)g_count);
    const bool done = wsmod_game_messages_deliver(g_id, copy, &result);
    g_delivering = false;
    wsmod_log("message_injector: the game returned 0x%llx%s", (unsigned long long)result,
              done ? "" : " (not delivered)");
}

/// Reads the settings and starts watching the message handler.
///
/// @param settings  The [message_injector] section of diagnostics.ini.
static void apply(const WSModIniSection* settings) {
    static WSModMessageInjectorOptions options; // keep its patch off the stack
    char error[200];
    if (!wsmod_message_injector_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("message_injector: [message_injector] rejected, nothing changed (%s)", error);
        return;
    }
    if (!options.id) {
        wsmod_log("message_injector: set id to a message number (1 to 0x%x) to use it, nothing hooked",
                  WSMOD_MESSAGE_INJECTOR_MAX_ID);
        return;
    }
    g_id = options.id;
    g_size = options.size;
    g_deliver = options.deliver;
    g_delay_ms = (uint64_t)options.delay_seconds * 1000;
    g_count = options.count;
    g_patch = options.patch;
    const WSModMessageObserver observer = {.before = message_started, .after = message_done};
    if (!wsmod_game_messages_observe(&observer)) {
        wsmod_log("message_injector: could not watch the message handler, nothing done");
        return;
    }
    wsmod_log("message_injector: watching for message 0x%04x, keeping %u bytes, %s", (unsigned)options.id,
              (unsigned)options.size,
              options.deliver ? "will deliver a copy after the delay" : "capture only (deliver = no)");
}

const WSModFeature wsmod_message_injector_feature = {
        .name = "message_injector",
        .enabled_by_default = false,
        .description = WSMOD_MESSAGE_INJECTOR_DESCRIPTION,
        .default_settings = WSMOD_MESSAGE_INJECTOR_DEFAULT_SETTINGS,
        .keys = WSMOD_MESSAGE_INJECTOR_KEYS,
        .apply = apply,
    };
