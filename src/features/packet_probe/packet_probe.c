// packet_probe.c - hooks the game's receive function and logs what it is handed
//
// The detour writes the log lines, then passes straight through to the game, so nothing about the game changes. The
// function is hooked only if its first bytes are the ones this build is known to have.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "packet_probe.h"

#include "../../platform/game_image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"
#include "../../utils/byte_pattern.h"

#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>

// RVA from the decompilation of the 2018 client (build 16042), with the bytes expected at its start. The function
// takes (session, context, connection kind, message number, message object) and is called through a vtable slot
// once per message from the server, after the packet has been decrypted.
static constexpr uint32_t RECEIVE_RVA = 0x14f10;
#define RECEIVE_PROLOGUE "48 89 5C 24 08 44 89 44 24 18 55 56 57 41 54 41"

static constexpr size_t DUMP_BYTES = 0x60; // how much of each object is written
static constexpr size_t DUMP_LINE_BYTES = 16; // bytes per log line
static constexpr uint32_t DEFAULT_DUMP_FIRST = 12;
static constexpr uint32_t MAX_DUMP_FIRST = 1000;
static constexpr size_t PAGE_BYTES = 4096;

static const char* const KEYS[] = {"log_ids", "dump_first", nullptr};

static uint64_t (*g_real_receive)(int64_t, void*, int, uint32_t, void**);
static bool g_log_ids;
static uint32_t g_dump_first;
static _Atomic uint32_t g_dumped; // how many messages have been dumped so far

/// Writes the bytes at an address as hex lines, 16 to a line, reading in chunks that stay inside one page so
/// that an object at the end of a mapping still reads as far as it goes.
///
/// @param label    A short name for the object, written on each line.
/// @param address  Where the object starts.
/// @param size     How many bytes to show at most.
static void dump_bytes(const char* label, const uint64_t address, const size_t size) {
    uint8_t bytes[DUMP_BYTES];
    size_t have = 0;
    while (have < size) {
        size_t chunk = PAGE_BYTES - ((address + have) % PAGE_BYTES);
        if (chunk > size - have) {
            chunk = size - have;
        }
        if (!wsmod_memory_read(address + have, bytes + have, chunk)) {
            break;
        }
        have += chunk;
    }
    if (have == 0) {
        wsmod_log("packet_probe:   %s at 0x%llx: unreadable", label, (unsigned long long)address);
        return;
    }
    for (size_t line = 0; line < have; line += DUMP_LINE_BYTES) {
        char text[DUMP_LINE_BYTES * 3 + 1];
        size_t used = 0;
        for (size_t i = line; i < line + DUMP_LINE_BYTES && i < have; i++) {
            used += (size_t)snprintf(text + used, sizeof text - used, "%02x ", bytes[i]);
        }
        wsmod_log("packet_probe:   %s+0x%02x %s", label, (unsigned)line, text);
    }
}

/// Writes the raw bytes of the message object, of what its first word points to, and of what that one points to, so
/// the layout of the object can be worked out by comparing messages.
///
/// @param message  The message object (the function's last argument).
static void dump_message(void** message) {
    uint64_t first = 0, second = 0;
    dump_bytes("message", (uint64_t)(uintptr_t)message, DUMP_BYTES);
    if (wsmod_memory_read((uint64_t)(uintptr_t)message, &first, sizeof first) && first) {
        dump_bytes("*message", first, DUMP_BYTES);
        if (wsmod_memory_read(first, &second, sizeof second) && second) {
            dump_bytes("**message", second, DUMP_BYTES);
        }
    }
}

/// Replacement for the receive function. Logs the call, then lets the game receive the message as usual.
///
/// @param session     The game's network session object, passed through.
/// @param context     Passed through.
/// @param connection  Which connection the message came in on, passed through.
/// @param message_id  The message's number.
/// @param message     The message object, passed through.
/// @return The game's own result.
static uint64_t receive_detour(const int64_t session, void* context, const int connection, const uint32_t message_id,
                               void** message) {
    if (g_log_ids) {
        wsmod_log("packet_probe: message 0x%04x connection %d session 0x%llx context 0x%llx object 0x%llx",
                  (unsigned)message_id, connection, (unsigned long long)session,
                  (unsigned long long)(uintptr_t)context, (unsigned long long)(uintptr_t)message);
    }
    if (atomic_load(&g_dumped) < g_dump_first) {
        atomic_fetch_add(&g_dumped, 1);
        wsmod_log("packet_probe: dump of message 0x%04x (connection %d, object 0x%llx)", (unsigned)message_id,
                  connection, (unsigned long long)(uintptr_t)message);
        dump_message(message);
    }
    return g_real_receive(session, context, connection, message_id, message);
}

/// Reads the settings, checks the game's code, and hooks the receive function.
///
/// @param settings  The [packet_probe] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    bool log_ids = false;
    uint32_t dump_first = DEFAULT_DUMP_FIRST;
    char error[160];
    if (!wsmod_ini_section_flag(settings, "log_ids", &log_ids, error, sizeof error) ||
        !wsmod_ini_section_uint(settings, "dump_first", 0, MAX_DUMP_FIRST, &dump_first, error, sizeof error)) {
        wsmod_log("packet_probe: [packet_probe] rejected, nothing changed (%s)", error);
        return;
    }
    WSModBytePattern expected;
    const void* actual = wsmod_game_image_rva_to_ptr(RECEIVE_RVA, WSMOD_MAX_PATTERN_BYTES);
    if (!actual || !wsmod_byte_pattern_parse(RECEIVE_PROLOGUE, &expected) ||
        !wsmod_byte_pattern_match(&expected, actual)) {
        wsmod_log("packet_probe: the receive function is not where this build expects, nothing hooked");
        return;
    }
    g_log_ids = log_ids;
    g_dump_first = dump_first;
    if (!wsmod_hook_install(RECEIVE_RVA, (void*)receive_detour, (void**)&g_real_receive)) {
        wsmod_log("packet_probe: hooking failed, messages will not be probed");
        return;
    }
    wsmod_log("packet_probe: probing the receive function (%u messages dumped%s)", (unsigned)dump_first,
              log_ids ? ", every message number logged" : "");
}

const WSModFeature wsmod_packet_probe_feature = {
        .name = "packet_probe",
        .enabled_by_default = false,
        .description =
        "# Off by default. A diagnostic: learns how a message from the server reaches the game's code. The first few\n"
        "# messages' raw bytes are written to wsmod.log. Changes nothing about the game.\n",
        .default_settings =
        "# how many of the first messages to write the raw bytes of (0-1000)\n"
        "# dump_first = 12\n"
        "# also log the number of every message received, with the addresses it was handed (a lot of lines)\n"
        "# log_ids = no\n",
        .keys = KEYS,
        .apply = apply,
    };
