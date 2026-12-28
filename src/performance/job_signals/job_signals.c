// job_signals.c - jobs without a system event (see job_signals.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "job_signals.h"

#include "signal_gate.h"

#include "../../platform/address_wait.h"
#include "../../platform/clock.h"
#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

// RVAs from the decompilation of build 16042, each with the bytes expected there
static constexpr uint32_t EVENT_MAKE_RVA = 0x1a1070;
#define EVENT_MAKE_START "48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 30"
static constexpr uint32_t EVENT_SET_RVA = 0x1a0020;
#define EVENT_SET_START "48 8B 49 10 48 FF 25"
static constexpr uint32_t EVENT_RESET_RVA = 0x1a0030;
#define EVENT_RESET_START "48 8B 49 10 48 FF 25"
static constexpr uint32_t EVENT_WAIT_RVA = 0x1a0040;
#define EVENT_WAIT_START "40 55 56 57 48 8D 6C 24 B9 48 81 EC B0 00 00 00 48 8B 49 10"
/// The job constructor FUN_1401c5c80's call of the event maker, for its done event (job +0x20).
static constexpr uint32_t JOB_EVENT_CALL_RVA = 0x1c5d47;
#define JOB_EVENT_CALL "E8 24 B3 FD FF"
static constexpr uint32_t JOB_EVENT_CALL_LENGTH = 5;

/// The game's allocator, FUN_14018b280, which the event's release gives the object back to.
static constexpr uint32_t ALLOCATE_RVA = 0x18b280;
#define ALLOCATE_START "48 89 5C 24 10 48 89 74 24 18 48 89 4C 24 08 57 48 83 EC 20 8B F2"
/// The methods of an event, C_140b5e790.
static constexpr uint32_t EVENT_METHODS_RVA = 0xb5e790;

/// An event object of the game's.
typedef struct {
    const void* methods;
    uint32_t references;
    WSModSignalGate gate; ///< Not used by the game: what its layout leaves free before the handle.
    HANDLE handle; ///< The system event; nullptr for a gate. The release closes it only if there is one.
} Event;
static_assert(sizeof(Event) == 0x18 && offsetof(Event, gate) == 0x0c && offsetof(Event, handle) == 0x10,
              "the game's event object");

/// The event maker (FUN_1401a1070): allocates an event object and creates its system event.
///
/// @param out            Receives the event object.
/// @param manual_reset   CreateEventW's bManualReset.
/// @param initially_set  CreateEventW's bInitialState.
/// @param name           The event's name, or nullptr for an unnamed one.
/// @param name_number    A number the game puts into the name.
/// @return 0 or 1 (a named event that already existed) when made, a negative HRESULT when not (*out unchanged).
typedef int32_t EventMake(void** out, int32_t manual_reset, int32_t initially_set, const int16_t* name,
                          int32_t name_number);

/// The event's set and reset (slots 2 and 3): SetEvent or ResetEvent on its handle. A detour returns the whole
/// register the game's function returned (the BOOL), or 1 when it answered itself.
///
/// @param event  The event object.
typedef uint64_t EventSignal(Event* event);

/// The event's wait (slot 4): WaitForSingleObject on its handle.
///
/// @param event       The event object.
/// @param timeout_ms  The timeout: 0 = only look, INFINITE = no limit.
/// @return Whether the wait ended with the event signalled (in the low byte).
typedef uint64_t EventWait(Event* event, uint32_t timeout_ms);

/// The game's allocator.
///
/// @param size       Bytes.
/// @param alignment  0: the usual one.
/// @return The memory, or nullptr.
typedef void* Allocate(size_t size, uint32_t alignment);

static EventMake make_detour;
static EventSignal set_detour;
static EventSignal reset_detour;
static EventWait wait_detour;

static EventMake* g_real_make;
static EventSignal* g_real_set;
static EventSignal* g_real_reset;
static EventWait* g_real_wait;

static Allocate* g_allocate;
static const void* g_event_methods;
static uintptr_t g_job_event_return; ///< the return address of the job constructor's call

/// While this file is there, new jobs get a system event. Only its own thread looks (watch_loop).
#define OFF_SWITCH_PATH "wsmod\\job_signals_off"
static WSModFileSwitch g_off_switch;
static atomic_bool g_off;

/// The time now, for a wait with a limit.
///
/// @return Milliseconds.
static double now_ms() {
    return wsmod_clock_ms(wsmod_clock_ticks());
}

static const WSModSignalGateHost HOST = {.sleep = wsmod_address_wait, .now_ms = now_ms};

/// Makes a job's event: as the game's maker does, but with a gate and without a system event.
///
/// @return The event, with one reference, or nullptr if there is no memory.
static Event* make_gated() {
    Event* event = g_allocate(sizeof *event, 0);
    if (event != nullptr) {
        event->methods = g_event_methods;
        event->references = 1;
        event->handle = nullptr;
        wsmod_signal_gate_init(&event->gate);
    }
    return event;
}

/// Replacement for the event maker: a job's event, which the constructor asks for as manual reset, not signalled and
/// without a name, is made here while the switch is not on. Any other is the game's, and its word is cleared.
///
/// @param out            Receives the event object.
/// @param manual_reset   Passed through.
/// @param initially_set  Passed through.
/// @param name           Passed through.
/// @param name_number    Passed through.
/// @return What the game's maker returned, or 0 for one made here.
static int32_t make_detour(void** out, const int32_t manual_reset, const int32_t initially_set,
                           const int16_t* name, const int32_t name_number) {
    const uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    const bool for_job = caller == g_job_event_return && manual_reset != 0 && initially_set == 0 && name == nullptr;
    if (for_job && !atomic_load_explicit(&g_off, memory_order_relaxed)) {
        Event* event = make_gated();
        if (event != nullptr) {
            *out = event;
            return 0;
        }
    }
    const int32_t result = g_real_make(out, manual_reset, initially_set, name, name_number);
    if (result >= 0 && *out != nullptr) {
        Event* event = *out;
        wsmod_signal_gate_init_ungated(&event->gate);
    }
    return result;
}

/// Replacement for the event's set: a gate wakes those who sleep on it, if there are any.
///
/// @param event  The event object, passed through.
/// @return What the game's set returned, or 1 (TRUE) for a gate.
static uint64_t set_detour(Event* event) {
    if (!wsmod_signal_gate_active(&event->gate)) {
        return g_real_set(event);
    }
    if (wsmod_signal_gate_set(&event->gate)) {
        wsmod_address_wake(&event->gate);
    }
    return 1;
}

/// Replacement for the event's reset.
///
/// @param event  The event object, passed through.
/// @return What the game's reset returned, or 1 (TRUE) for a gate.
static uint64_t reset_detour(Event* event) {
    if (!wsmod_signal_gate_active(&event->gate)) {
        return g_real_reset(event);
    }
    wsmod_signal_gate_reset(&event->gate);
    return 1;
}

/// Replacement for the event's wait.
///
/// @param event       The event object, passed through.
/// @param timeout_ms  The timeout, passed through: 0 only looks; INFINITE is -1, no limit.
/// @return What the game's wait returned, or for a gate 1 when it is signalled and 0 when not.
static uint64_t wait_detour(Event* event, const uint32_t timeout_ms) {
    if (!wsmod_signal_gate_active(&event->gate)) {
        return g_real_wait(event, timeout_ms);
    }
    if (timeout_ms == 0) {
        return wsmod_signal_gate_look(&event->gate) ? 1 : 0;
    }
    return wsmod_signal_gate_wait(&event->gate, (int32_t)timeout_ms, &HOST) ? 1 : 0;
}

/// Looks for the off switch's file.
///
/// @return Whether it came or went.
static bool look_at_switch() {
    const bool changed = wsmod_file_switch_changed(&g_off_switch, GetTickCount64());
    if (changed) {
        atomic_store(&g_off, g_off_switch.on);
    }
    return changed;
}

/// The off switch's thread.
///
/// @param unused  Nothing.
/// @return Nothing: it runs until the game exits.
static DWORD WINAPI watch_loop(void* unused) {
    (void)unused;
    for (;;) {
        Sleep(WSMOD_FILE_LOOK_INTERVAL_MS);
        if (look_at_switch()) {
            wsmod_log("job_signals: %s", atomic_load(&g_off)
                                             ? "off (" OFF_SWITCH_PATH " is there): new jobs get a system event"
                                             : "on again");
        }
    }
    return 0;
}

/// Sets the off switch up, looks at it for the first time and starts its thread.
static void start_switch() {
    if (!wsmod_file_switch_init(&g_off_switch, OFF_SWITCH_PATH)) {
        wsmod_log("job_signals: no off switch (the path could not be made)");
        return;
    }
    (void)look_at_switch();
    const HANDLE watcher = CreateThread(nullptr, 0, watch_loop, nullptr, 0, nullptr);
    if (watcher == nullptr) {
        wsmod_log("job_signals: no thread for the off switch (error %lu)", GetLastError());
        return;
    }
    CloseHandle(watcher);
}

/// Checks the game's code, then hooks the maker, set, reset and wait as one, so they take effect together or not at
/// all: without the maker the others would read the word of events it never wrote.
///
/// @param settings  Not read: the feature has no settings of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    if (!wsmod_game_image_matches_pattern(EVENT_MAKE_RVA, EVENT_MAKE_START) ||
        !wsmod_game_image_matches_pattern(EVENT_SET_RVA, EVENT_SET_START) ||
        !wsmod_game_image_matches_pattern(EVENT_RESET_RVA, EVENT_RESET_START) ||
        !wsmod_game_image_matches_pattern(EVENT_WAIT_RVA, EVENT_WAIT_START) ||
        !wsmod_game_image_matches_pattern(ALLOCATE_RVA, ALLOCATE_START) ||
        !wsmod_game_image_matches_pattern(JOB_EVENT_CALL_RVA, JOB_EVENT_CALL)) {
        wsmod_log("job_signals: the game's event code is not the build this knows, nothing changed");
        return;
    }
    if (!wsmod_address_wait_find()) {
        wsmod_log("job_signals: WaitOnAddress is missing (Windows 7?), nothing changed");
        return;
    }
    g_job_event_return = wsmod_game_image_base() + JOB_EVENT_CALL_RVA + JOB_EVENT_CALL_LENGTH;
    g_event_methods = wsmod_game_image_rva_to_ptr(EVENT_METHODS_RVA, sizeof(void*));
    g_allocate = (Allocate*)wsmod_game_image_rva_to_ptr(ALLOCATE_RVA, 1);
    if (g_event_methods == nullptr || g_allocate == nullptr) {
        wsmod_log("job_signals: the game's events are not in its image, nothing changed");
        return;
    }
    start_switch();
    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, EVENT_MAKE_RVA, (void*)make_detour, (void**)&g_real_make);
    wsmod_hook_list_add(&hooks, EVENT_SET_RVA, (void*)set_detour, (void**)&g_real_set);
    wsmod_hook_list_add(&hooks, EVENT_RESET_RVA, (void*)reset_detour, (void**)&g_real_reset);
    wsmod_hook_list_add(&hooks, EVENT_WAIT_RVA, (void*)wait_detour, (void**)&g_real_wait);
    if (!wsmod_hook_list_install(&hooks, "job_signals")) {
        wsmod_log("job_signals: hook failed, jobs keep their system events");
        return;
    }
    wsmod_log("job_signals: the job system's jobs do without a system event each%s",
              atomic_load(&g_off) ? "; off for now (" OFF_SWITCH_PATH " is there)" : "");
}

/// The defaults it changed: off until 0.2.0, so an older settings.ini's "enabled = no" is that old default.
static const WSModDefaultChange CHANGED_DEFAULTS[] = {
        {.version = "0.2.0", .key = "enabled", .value = "no"},
        {},
    };

const WSModFeature wsmod_job_signals_feature = {
        .name = "job_signals",
        .enabled_by_default = true,
        .description =
        "# Experimental, on by default. The game makes a system event for every job of its job system, signals it\n"
        "# when the job is done and closes it, though most jobs nobody waits for. Under Wine that costs some 30\n"
        "# microseconds a job, thousands of times a second, part of it while all other threads are kept waiting.\n"
        "# This has the jobs do without. Creating the file wsmod\\job_signals_off in the game folder gives new jobs\n"
        "# their system events back while it exists.\n",
        .default_settings = nullptr,
        .diagnostics_settings = nullptr,
        .keys = nullptr,
        .changed_defaults = CHANGED_DEFAULTS,
        .apply = apply,
    };
