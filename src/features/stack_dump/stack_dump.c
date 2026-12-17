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

static char g_trigger_path[WSMOD_MAX_PATH];
static DWORD g_main_thread_id; // the thread that ran apply: the game's main thread

/// Thread body: wait for the trigger file, dump, delete the file, repeat.
///
/// @param unused  Not used.
/// @return Never returns.
static DWORD WINAPI watcher_thread([[maybe_unused]] LPVOID unused) {
    while (true) {
        Sleep(POLL_MILLISECONDS);
        if (wsmod_files_exists(g_trigger_path)) {
            DeleteFileA(g_trigger_path);
            wsmod_stack_log_all_threads(g_main_thread_id, wsmod_object_dump_frame);
        }
    }
    // C23's unreachable() is not in MinGW-w64's <stddef.h>
    __builtin_unreachable();
}

/// Works out the trigger path and starts the watcher thread.
///
/// @param settings  The [stack_dump] section of settings.ini (it has no keys of its own).
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    if (!wsmod_files_install_path(TRIGGER_RELATIVE_PATH, g_trigger_path, sizeof g_trigger_path)) {
        wsmod_log("stack_dump: watcher not started (path too long)");
        return;
    }
    g_main_thread_id = GetCurrentThreadId();

    const HANDLE thread = CreateThread(nullptr, 0, watcher_thread, nullptr, 0, nullptr);
    if (!thread) {
        wsmod_log("stack_dump: watcher not started (error %lu)", GetLastError());
        return;
    }
    CloseHandle(thread);
    wsmod_log("stack_dump: watching for %s", g_trigger_path);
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
