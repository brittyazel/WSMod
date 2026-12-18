// game_command_line.c - the GetCommandLineW hook
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "game_command_line.h"

#include "game_image.h"
#include "hook.h"

#include <windows.h>

#include <string.h>

static constexpr int MAX_LINE = 2048;

static wchar_t g_line[MAX_LINE]; // kept for the life of the process: the game holds the pointer we return

/// kernel32!GetCommandLineW: returns the process's command line.
typedef LPWSTR WINAPI ProcessCommandLine();

// declared through the type, so the compiler checks that the detour matches the function it replaces
static ProcessCommandLine get_command_line_detour;

static ProcessCommandLine* g_real_get_command_line;

/// Replacement for GetCommandLineW: the game gets the line we were given, every other caller the real one.
///
/// @return The command line to report to this caller.
static LPWSTR WINAPI get_command_line_detour() {
    return wsmod_game_image_contains(__builtin_return_address(0)) ? g_line : g_real_get_command_line();
}

/// Copies the line and installs the hook.
bool wsmod_game_command_line_show(const wchar_t* line) {
    const size_t count = wcslen(line);
    if (count + 1 > MAX_LINE) {
        return false;
    }
    memcpy(g_line, line, (count + 1) * sizeof(wchar_t));
    return wsmod_hook_install_api(L"kernel32.dll", "GetCommandLineW", (void*)get_command_line_detour,
                                  (void**)&g_real_get_command_line);
}
