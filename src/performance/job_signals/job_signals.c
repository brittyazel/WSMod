// job_signals.c - gating the job system's done events (see job_signals.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "job_signals.h"

#include "options.h"
#include "signal_gate.h"

#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdatomic.h>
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

/// Where the gate lives in an event object (C_140b5e790: vtable, a 32-bit reference count at +0x08, 4 bytes of
/// padding, the handle at +0x10).
static constexpr size_t EVENT_GATE = 0x0c;

/// How often debug_log_counts logs, in milliseconds.
static constexpr DWORD LOG_INTERVAL_MS = 10000;
/// How often the off switch is looked for, in milliseconds.
static constexpr DWORD SWITCH_INTERVAL_MS = 1000;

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
typedef uint64_t EventSignal(uint8_t* event);

/// The event's wait (slot 4): WaitForSingleObject on its handle.
///
/// @param event       The event object.
/// @param timeout_ms  The timeout: 0 = only look, INFINITE = no limit.
/// @return Whether the wait ended with the event signalled (in the low byte).
typedef uint64_t EventWait(uint8_t* event, uint32_t timeout_ms);

static EventMake make_detour;
static EventSignal set_detour;
static EventSignal reset_detour;
static EventWait wait_detour;

static EventMake* g_real_make;
static EventSignal* g_real_set;
static EventSignal* g_real_reset;
static EventWait* g_real_wait;

static uintptr_t g_job_event_return; ///< the return address of the job constructor's call
static bool g_count; ///< debug_log_counts
/// wsmod\job_signals_off is there: every set signals the system's event, as the game does (to compare). Gates stay
/// gated (the flag and the waiters are still kept), so switching either way while the game runs is safe.
static atomic_bool g_always_signal;
static WSModFileSwitch g_off_switch;

// debug_log_counts' counts since the last log
static atomic_uint g_made;
static atomic_uint g_sets_skipped, g_sets_real;
static atomic_uint g_resets_skipped, g_resets_real;
static atomic_uint g_waits_answered, g_waits_real;
static atomic_uint g_looks_answered, g_looks_real;

/// Finds an event object's gate.
///
/// @param event  The event object.
/// @return Its gate.
static WSModSignalGate* gate_of(uint8_t* event) {
    return (WSModSignalGate*)(event + EVENT_GATE);
}

/// Adds one to a debug_log_counts count, when debug_log_counts is on.
///
/// @param counter  The count.
static void count(atomic_uint* counter) {
    if (g_count) {
        atomic_fetch_add_explicit(counter, 1, memory_order_relaxed);
    }
}

/// Replacement for the event maker: makes the event, then gates it if the job constructor made it as a job's done
/// event, and otherwise clears its word.
///
/// @param out            Receives the event object, passed through.
/// @param manual_reset   Passed through.
/// @param initially_set  Passed through.
/// @param name           Passed through.
/// @param name_number    Passed through.
/// @return What the game's maker returned.
static int32_t make_detour(void** out, const int32_t manual_reset, const int32_t initially_set,
                           const int16_t* name, const int32_t name_number) {
    const uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    const int32_t result = g_real_make(out, manual_reset, initially_set, name, name_number);
    if (result < 0 || *out == nullptr) {
        return result;
    }
    WSModSignalGate* gate = gate_of(*out);
    if (caller == g_job_event_return && manual_reset != 0 && name == nullptr) {
        wsmod_signal_gate_init(gate, initially_set != 0);
        count(&g_made);
    }
    else {
        wsmod_signal_gate_init_ungated(gate);
    }
    return result;
}

/// Replacement for the event's set: a gated event's set signals the real event only if a thread waits on it.
///
/// @param event  The event object, passed through.
/// @return What the game's set returned, or 1 (TRUE) when the gate answered.
static uint64_t set_detour(uint8_t* event) {
    WSModSignalGate* gate = gate_of(event);
    if (!wsmod_signal_gate_active(gate)) {
        return g_real_set(event);
    }
    if (atomic_load_explicit(&g_always_signal, memory_order_relaxed)) {
        wsmod_signal_gate_set_always(gate);
        count(&g_sets_real);
        return g_real_set(event);
    }
    if (!wsmod_signal_gate_set(gate)) {
        count(&g_sets_skipped);
        return 1;
    }
    count(&g_sets_real);
    return g_real_set(event);
}

/// Replacement for the event's reset: a gated event's reset resets the real event only if it was ever signalled.
///
/// @param event  The event object, passed through.
/// @return What the game's reset returned, or 1 (TRUE) when the gate answered.
static uint64_t reset_detour(uint8_t* event) {
    WSModSignalGate* gate = gate_of(event);
    if (!wsmod_signal_gate_active(gate)) {
        return g_real_reset(event);
    }
    if (!wsmod_signal_gate_reset(gate)) {
        count(&g_resets_skipped);
        return 1;
    }
    count(&g_resets_real);
    return g_real_reset(event);
}

/// Replacement for the event's wait: a gated event answers from its flag when it can; a wait that may block
/// registers as a waiter before it looks, then waits on the real event.
///
/// @param event       The event object, passed through.
/// @param timeout_ms  The timeout, passed through.
/// @return 1 when the event is signalled, 0 when not, or what the game's wait returned.
static uint64_t wait_detour(uint8_t* event, const uint32_t timeout_ms) {
    WSModSignalGate* gate = gate_of(event);
    if (!wsmod_signal_gate_active(gate)) {
        return g_real_wait(event, timeout_ms);
    }
    if (timeout_ms == 0) {
        const WSModSignalGateAnswer answer = wsmod_signal_gate_look(gate);
        if (answer != WSMOD_SIGNAL_GATE_ASK_REAL) {
            count(&g_looks_answered);
            return answer == WSMOD_SIGNAL_GATE_IS_SET ? 1 : 0;
        }
        count(&g_looks_real);
        return g_real_wait(event, timeout_ms);
    }
    if (wsmod_signal_gate_wait_begin(gate) == WSMOD_SIGNAL_GATE_IS_SET) {
        count(&g_waits_answered);
        return 1;
    }
    count(&g_waits_real);
    const uint64_t result = g_real_wait(event, timeout_ms);
    wsmod_signal_gate_wait_end(gate);
    return result;
}

/// The debug_log_counts thread: logs the counts every 10 seconds, from its own thread so no log line is ever
/// written while the game's lock is held.
///
/// @param unused  Nothing.
/// @return Nothing: it runs until the game exits.
static DWORD WINAPI log_loop(void* unused) {
    (void)unused;
    for (;;) {
        Sleep(LOG_INTERVAL_MS);
        wsmod_log("job_signals: in 10 s, %u job events made; signals: %u skipped, %u to the system (a thread "
                  "waited); resets: %u skipped, %u to the system; waits: %u answered at once, %u on the system's "
                  "event; looks: %u answered, %u to the system",
                  atomic_exchange(&g_made, 0), atomic_exchange(&g_sets_skipped, 0),
                  atomic_exchange(&g_sets_real, 0), atomic_exchange(&g_resets_skipped, 0),
                  atomic_exchange(&g_resets_real, 0), atomic_exchange(&g_waits_answered, 0),
                  atomic_exchange(&g_waits_real, 0), atomic_exchange(&g_looks_answered, 0),
                  atomic_exchange(&g_looks_real, 0));
    }
    return 0;
}

/// The off switch's thread: looks for wsmod\job_signals_off once a second.
///
/// @param unused  Nothing.
/// @return Nothing: it runs until the game exits.
static DWORD WINAPI watch_loop(void* unused) {
    (void)unused;
    for (;;) {
        Sleep(SWITCH_INTERVAL_MS);
        if (wsmod_file_switch_changed(&g_off_switch, GetTickCount64())) {
            atomic_store(&g_always_signal, g_off_switch.on);
            wsmod_log("job_signals: %s", g_off_switch.on
                                             ? "off (wsmod\\job_signals_off is there): every signal "
                                             "goes to the system's event, as the game does"
                                             : "on again");
        }
    }
    return 0;
}

/// Checks the game's code, then hooks the maker, set, reset and wait as one, so they take effect together or not at
/// all: a set, reset or wait hooked without the maker would read the word beside events the maker never gated.
///
/// @param settings  The [job_signals] section.
static void apply(const WSModIniSection* settings) {
    WSModJobSignalsOptions options;
    char error[160];
    if (!wsmod_job_signals_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("job_signals: [job_signals] rejected, nothing changed (%s)", error);
        return;
    }
    if (!wsmod_game_image_matches_pattern(EVENT_MAKE_RVA, EVENT_MAKE_START) ||
        !wsmod_game_image_matches_pattern(EVENT_SET_RVA, EVENT_SET_START) ||
        !wsmod_game_image_matches_pattern(EVENT_RESET_RVA, EVENT_RESET_START) ||
        !wsmod_game_image_matches_pattern(EVENT_WAIT_RVA, EVENT_WAIT_START) ||
        !wsmod_game_image_matches_pattern(JOB_EVENT_CALL_RVA, JOB_EVENT_CALL)) {
        wsmod_log("job_signals: the game's event code is not the build this knows, nothing changed");
        return;
    }
    g_count = options.debug_log_counts;
    g_job_event_return = wsmod_game_image_base() + JOB_EVENT_CALL_RVA + JOB_EVENT_CALL_LENGTH;

    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, EVENT_MAKE_RVA, (void*)make_detour, (void**)&g_real_make);
    wsmod_hook_list_add(&hooks, EVENT_SET_RVA, (void*)set_detour, (void**)&g_real_set);
    wsmod_hook_list_add(&hooks, EVENT_RESET_RVA, (void*)reset_detour, (void**)&g_real_reset);
    wsmod_hook_list_add(&hooks, EVENT_WAIT_RVA, (void*)wait_detour, (void**)&g_real_wait);
    if (!wsmod_hook_list_install(&hooks, "job_signals")) {
        wsmod_log("job_signals: hook failed, nothing gated");
        return;
    }
    if (g_count) {
        const HANDLE logger = CreateThread(nullptr, 0, log_loop, nullptr, 0, nullptr);
        if (logger == nullptr) {
            wsmod_log("job_signals: no thread for debug_log_counts (error %lu)", GetLastError());
        }
        else {
            CloseHandle(logger);
        }
    }
    if (!wsmod_file_switch_init(&g_off_switch, "wsmod\\job_signals_off", SWITCH_INTERVAL_MS)) {
        wsmod_log("job_signals: no off switch (the path could not be made)");
    }
    else {
        atomic_store(&g_always_signal, wsmod_file_switch_changed(&g_off_switch, GetTickCount64()) && g_off_switch.on);
        const HANDLE watcher = CreateThread(nullptr, 0, watch_loop, nullptr, 0, nullptr);
        if (watcher == nullptr) {
            wsmod_log("job_signals: no thread for the off switch (error %lu)", GetLastError());
        }
        else {
            CloseHandle(watcher);
        }
    }
    wsmod_log("job_signals: the job system's done signals are skipped when no thread waits%s",
              atomic_load(&g_always_signal) ? "; off for now (wsmod\\job_signals_off is there)" : "");
}

/// The defaults it changed: off until 0.2.0, so an older settings.ini's "enabled = no" is that old default.
static const WSModDefaultChange CHANGED_DEFAULTS[] = {
        {.version = "0.2.0", .key = "enabled", .value = "no"},
        {},
    };

const WSModFeature wsmod_job_signals_feature = {
        .name = "job_signals",
        .enabled_by_default = true,
        .description = WSMOD_JOB_SIGNALS_DESCRIPTION,
        .default_settings = nullptr,
        .diagnostics_settings = WSMOD_JOB_SIGNALS_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_JOB_SIGNALS_KEYS,
        .changed_defaults = CHANGED_DEFAULTS,
        .apply = apply,
    };
