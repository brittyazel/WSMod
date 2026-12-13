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

// get_command_line_detour: replacement for kernel32!GetCommandLineW. The return address tells us who
// is asking: the game gets the override, every other caller still gets the real line.
static LPWSTR WINAPI get_command_line_detour() {
    return wsmod_game_image_contains(__builtin_return_address(0)) ? g_override : g_real_get_command_line();
}

// wsmod_process_command_line: the real command line.
const wchar_t* wsmod_process_command_line() {
    return GetCommandLineW();
}

// wsmod_process_override_command_line: stores the line and hooks GetCommandLineW.
bool wsmod_process_override_command_line(wchar_t* line) {
    g_override = line;
    return wsmod_hook_install_api(L"kernel32.dll", "GetCommandLineW", (void*)get_command_line_detour,
                                  (void**)&g_real_get_command_line);
}
