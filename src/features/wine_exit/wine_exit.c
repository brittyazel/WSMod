// wine_exit.c - ending the process directly when the game exits
//
// Hooks kernel32!ExitProcess. A call from inside the game image is logged (with its call stack, to show why
// the game quit) and turned into TerminateProcess; every other caller exits normally.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "wine_exit.h"

#include "../../platform/game_image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/process.h"
#include "../../platform/stack_trace.h"

#include <windows.h>

static VOID (WINAPI *g_real_exit_process)(UINT);

/// Replacement for kernel32!ExitProcess. When the game asks to exit, log it and terminate at once, skipping
/// the DLL-detach and thread-teardown phase that can hang under Wine. Other callers exit normally.
///
/// @param code  The exit code the caller asked for.
static VOID WINAPI exit_process_detour(const UINT code) {
    if (wsmod_game_image_contains(__builtin_return_address(0))) {
        wsmod_log("wine_exit: game requested exit (code %u), terminating process", code);
        wsmod_stack_log_current_thread("wine_exit: called from");
        TerminateProcess(GetCurrentProcess(), code);
    }
    g_real_exit_process(code);
}

/// Under Wine, hooks ExitProcess so the game's exit ends the process immediately.
///
/// @param settings  The [wine_exit] section of settings.ini (it has no keys of its own).
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    if (!wsmod_process_is_wine()) {
        return;
    }
    wsmod_log("wine_exit: running under Wine, game exit will terminate the process directly");
    if (!wsmod_hook_install_api(L"kernel32.dll", "ExitProcess", (void*)exit_process_detour,
                                (void**)&g_real_exit_process)) {
        wsmod_log("wine_exit: hook failed, normal shutdown kept");
    }
}

const WSModFeature wsmod_wine_exit_feature = {
        .name = "wine_exit",
        .enabled_by_default = false,
        .default_settings =
        "# Off by default. Under Wine the game can hang while exiting; when it asks to exit, this ends the process\n"
        "# at once instead of running the normal shutdown. Does nothing on real Windows.\n"
        "# enabled = yes\n",
        .keys = nullptr,
        .apply = apply,
    };
