// stack_dump.c - the trigger file and its watcher thread
//
// The stack walking itself is the platform's stack_trace and the object inspection is object_dump; this only
// decides when to run them.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "stack_dump.h"

#include "../../platform/files.h"
#include "../../platform/log.h"
#include "../../platform/stack_trace.h"
#include "object_dump.h"

#include <windows.h>

#include <string.h>

// creating this file (empty is fine) while the game is hung makes the loader log every thread's stack
#define TRIGGER_RELATIVE_PATH "wsmod\\dump_stacks"
#define POLL_MILLISECONDS 1000

static WSModFileSwitch g_trigger; // looked for each time the watcher wakes
static DWORD g_main_thread_id; // the thread that ran apply: the game's main thread

/// Each time the trigger file appears (on the watcher's thread): logs every thread's stack, and for the game's main
/// thread the objects its frames' saved registers point to.
///
/// @param unused  Not used.
static void dump([[maybe_unused]] void* unused) {
    wsmod_stack_log_all_threads(g_main_thread_id, wsmod_object_dump_frame);
}

/// Works out the trigger path and starts the watcher thread.
///
/// @param settings  The [stack_dump] section of diagnostics.ini (it has no keys of its own).
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    if (!wsmod_file_switch_init(&g_trigger, TRIGGER_RELATIVE_PATH, 0)) {
        wsmod_log("stack_dump: watcher not started (path too long)");
        return;
    }
    g_main_thread_id = GetCurrentThreadId();

    if (!wsmod_file_switch_watch(&g_trigger, POLL_MILLISECONDS, dump, nullptr)) {
        wsmod_log("stack_dump: watcher not started");
        return;
    }
    wsmod_log("stack_dump: watching for %s", g_trigger.path);
}

const WSModFeature wsmod_stack_dump_feature = {
        .name = "stack_dump",
        .enabled_by_default = false,
        .description =
        "# Off by default. A diagnostic: while the game is hung, create an empty file named wsmod\\dump_stacks in the\n"
        "# game folder and every thread's call stack is written to wsmod.log. Changes nothing about the game.\n",
        .default_settings = nullptr,
        .keys = nullptr,
        .apply = apply,
    };
