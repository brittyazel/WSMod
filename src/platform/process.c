// process.c - the process's command line
//
// Reads GetCommandLineW and hooks it so the game, and only the game, sees an overridden line.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "process.h"

#include "game_image.h"
#include "hook.h"

#include <windows.h>

static LPWSTR (WINAPI *g_real_get_command_line)(void);
static wchar_t* g_override; // the line the game is shown

/// Replacement for kernel32!GetCommandLineW. The return address tells us who is asking: the game gets
/// the override, every other caller still gets the real line.
///
/// @return The command line to report to this caller.
static LPWSTR WINAPI get_command_line_detour() {
    return wsmod_game_image_contains(__builtin_return_address(0)) ? g_override : g_real_get_command_line();
}

/// The process's real command line (UTF-16), as Windows reports it.
const wchar_t* wsmod_process_command_line() {
    return GetCommandLineW();
}

/// Makes the game see a different command line. Code inside the game image is told the command line
/// is `line`; every other caller (Windows, other DLLs) still gets the real one. Hooks
/// kernel32!GetCommandLineW.
bool wsmod_process_override_command_line(wchar_t* line) {
    g_override = line;
    return wsmod_hook_install_api(L"kernel32.dll", "GetCommandLineW", (void*)get_command_line_detour,
                                  (void**)&g_real_get_command_line);
}
