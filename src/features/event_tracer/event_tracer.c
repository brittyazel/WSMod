// event_tracer.c - hooks the message handler and the event firer, and logs each event with its message
//
// Two things cooperate. An observer of the game's message handler (the shared hook in platform/game_messages)
// records which message is being handled; the detour on the function that fires a Lua event writes the log line,
// naming that message. Both pass straight through to the game, so nothing about the game changes. Each target is
// hooked only if its first bytes are the ones this build is known to have.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "event_tracer.h"

#include "event_format.h"
#include "../../platform/game_image.h"
#include "../../platform/game_messages.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"
#include "../../utils/byte_pattern.h"

#include <windows.h>

#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

// RVAs from the decompilation of the 2018 client (build 16042), each with the bytes expected at its start
static constexpr uint32_t FIRE_EVENT_RVA = 0xea400; // fires a Lua event: (context, name, format, pointer to arguments)
#define FIRE_EVENT_PROLOGUE "4C 89 4C 24 20 4C 89 44 24 18 53 55 56 57 41 54"

static constexpr size_t NAME_BYTES = 96; // longest event name or format string shown
static constexpr size_t PAGE_BYTES = 4096;
// reads stay inside one page, so a string near the end of the mapping still reads

static const char* const KEYS[] = {"log_messages", "messages_only", nullptr};

static uint8_t (*g_real_fire_event)(int64_t, const char*, const char*, const uint64_t*);
static bool g_log_messages;
static bool g_messages_only;

// the message being handled, as (thread id << 32 | message id), or 0 when none is: events fired from the same
// thread while it is set belong to that message
static _Atomic uint64_t g_handling;

/// Reads memory for the event formatter, through the platform's fault-safe read.
///
/// @param address  Where to read from.
/// @param out      Receives the bytes.
/// @param size     How many bytes to copy.
/// @param context  Not used.
/// @return True if all `size` bytes were copied.
static bool read_memory(const uint64_t address, void* out, const size_t size, [[maybe_unused]] void* context) {
    return wsmod_memory_read(address, out, size);
}

/// Copies a C string out of the game's memory, a chunk at a time so that a string at the end of a page reads.
///
/// @param address  Where the string starts.
/// @param out      Receives the text, always terminated.
/// @param size     Size of `out`, in bytes. A longer string is cut.
static void read_text(const uint64_t address, char* out, const size_t size) {
    size_t length = 0;
    while (length + 1 < size) {
        size_t chunk = PAGE_BYTES - ((address + length) % PAGE_BYTES);
        if (chunk > size - 1 - length) {
            chunk = size - 1 - length;
        }
        if (!wsmod_memory_read(address + length, out + length, chunk)) {
            break;
        }
        const char* end = memchr(out + length, '\0', chunk);
        if (end) {
            length = (size_t)(end - out);
            break;
        }
        length += chunk;
    }
    out[length] = '\0';
}

/// Runs before the game handles a message: notes which message is being handled for as long as the game handles it.
///
/// @param context  Not used.
/// @param id       The message's number.
/// @param message  Not used.
/// @return The previous note, which `message_done` gives back (handlers can nest).
static uint64_t message_started([[maybe_unused]] void* context, const uint32_t id,
                                [[maybe_unused]] void* message) {
    const uint64_t previous = atomic_load(&g_handling);
    atomic_store(&g_handling, ((uint64_t)GetCurrentThreadId() << 32) | id);
    if (g_log_messages) {
        wsmod_log("event_tracer: message 0x%04x", (unsigned)id);
    }
    return previous;
}

/// Runs after the game has handled a message: gives back the note that was there before it.
///
/// @param context   Not used.
/// @param previous  What `message_started` returned.
/// @param id        Not used.
/// @param message   Not used.
static void message_done([[maybe_unused]] void* context, const uint64_t previous, [[maybe_unused]] const uint32_t id,
                         [[maybe_unused]] void* message) {
    atomic_store(&g_handling, previous);
}

/// Replacement for the function that fires a Lua event. Writes one log line with the event's name, the argument
/// letters and values, and the message being handled if there is one, then fires the event as usual.
///
/// @param context    The game's event context, passed through.
/// @param name       The event's name, a C string.
/// @param format     One letter per argument, a C string.
/// @param arguments  Pointer to the 8-byte argument slots.
/// @return The game's own result.
static uint8_t fire_event_detour(const int64_t context, const char* name, const char* format,
                                 const uint64_t* arguments) {
    const uint64_t handling = atomic_load(&g_handling);
    const bool in_message = handling != 0 && (uint32_t)(handling >> 32) == GetCurrentThreadId();
    if (in_message || !g_messages_only) {
        char event[NAME_BYTES], letters[NAME_BYTES], text[512] = "";
        uint64_t slots[WSMOD_EVENT_FORMAT_MAX_ARGS] = {0};
        read_text((uint64_t)(uintptr_t)name, event, sizeof event);
        read_text((uint64_t)(uintptr_t)format, letters, sizeof letters);
        size_t count = strlen(letters);
        if (count > WSMOD_EVENT_FORMAT_MAX_ARGS) {
            count = WSMOD_EVENT_FORMAT_MAX_ARGS;
        }
        if (count && wsmod_memory_read((uint64_t)(uintptr_t)arguments, slots, count * sizeof slots[0])) {
            (void)wsmod_event_format_args(letters, slots, count, read_memory, nullptr, text, sizeof text);
        }
        if (in_message) {
            wsmod_log("event_tracer: message 0x%04x fired %s (%s) %s", (unsigned)(handling & 0xffffffff), event,
                      letters, text);
        }
        else {
            wsmod_log("event_tracer: no message fired %s (%s) %s", event, letters, text);
        }
    }
    return g_real_fire_event(context, name, format, arguments);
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

/// Reads the settings and hooks the two functions. If either is not where this build has it, nothing is hooked at
/// all, so the log never claims a link between messages and events it cannot see.
///
/// @param settings  The [event_tracer] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    bool log_messages = false;
    bool messages_only = false;
    char error[160];
    if (!wsmod_ini_section_flag(settings, "log_messages", &log_messages, error, sizeof error) ||
        !wsmod_ini_section_flag(settings, "messages_only", &messages_only, error, sizeof error)) {
        wsmod_log("event_tracer: [event_tracer] rejected, nothing changed (%s)", error);
        return;
    }
    if (!prologue_matches(FIRE_EVENT_RVA, FIRE_EVENT_PROLOGUE)) {
        wsmod_log("event_tracer: the event firer is not where this build expects, nothing hooked");
        return;
    }
    g_log_messages = log_messages;
    g_messages_only = messages_only;
    const WSModMessageObserver observer = {.before = message_started, .after = message_done};
    if (!wsmod_game_messages_observe(&observer) ||
        !wsmod_hook_install(FIRE_EVENT_RVA, (void*)fire_event_detour, (void**)&g_real_fire_event)) {
        wsmod_log("event_tracer: hooking failed, events will not be traced");
        return;
    }
    wsmod_log("event_tracer: logging events with the message that fired them%s", messages_only ? " (only those)" : "");
}

const WSModFeature wsmod_event_tracer_feature = {
        .name = "event_tracer",
        .enabled_by_default = false,
        .description =
        "# Off by default. A diagnostic for mapping the protocol: every Lua event the game fires is written to\n"
        "# wsmod.log with the number of the server message being handled when it fired. Changes nothing about the game.\n",
        .default_settings =
        "# also log every server message, even those that fire no event (a lot of lines)\n"
        "# log_messages = no\n"
        "# log only events fired while a server message is handled, leaving out those from the interface and timers\n"
        "# messages_only = no\n",
        .keys = KEYS,
        .apply = apply,
    };
