// cmdline_hook.c - gives the game its rewritten command line
//
// Hooks kernel32!GetCommandLineW. The detour answers calls from inside the game image with the
// rewritten line and everyone else with the real one.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "cmdline_hook.h"

#include "cmdline_rewrite.h"
#include "../platform/hook.h"
#include "../platform/game_image.h"
#include "../platform/log.h"

#include <wchar.h>
#include <windows.h>

constexpr int MAX_COMMAND_LINE = 2048; // Windows' own limit is 32767; the game's arguments are far shorter

static LPWSTR (WINAPI *g_real_get_command_line)(
    void);
static wchar_t g_rewritten[MAX_COMMAND_LINE]; // built once, so the pointer we return stays valid

// get_command_line_detour: replacement for kernel32!GetCommandLineW. The game gets the rewritten
// line, every other caller (Windows, other DLLs) still gets the real one.
static LPWSTR WINAPI get_command_line_detour() {
    // The return address tells us who is asking. Only the game itself gets the rewritten line.
    return wsmod_game_image_contains(__builtin_return_address(0)) ? g_rewritten : g_real_get_command_line();
}

// wsmod_cmdline_hook_install: builds the rewritten line from the process's real command line and,
// only if it differs, hooks GetCommandLineW. Returns false, leaving the command line untouched, if the
// result does not fit or the hook cannot be installed. `wanted_args` NULL supplements nothing.
bool wsmod_cmdline_hook_install(const wchar_t* wanted_args) {
    const wchar_t* real = GetCommandLineW();

    // build the new line now, from the real one, before the hook exists
    if (!wsmod_cmdline_rewrite(real, wanted_args, g_rewritten, MAX_COMMAND_LINE)) {
        wsmod_log("server: command line too long, left unchanged");
        return false;
    }

    // already what the game expects (e.g. started by an old starter script): nothing to hook
    if (wcscmp(real, g_rewritten) == 0) {
        wsmod_log("server: command line already in the form the game expects, left as is");
        return true;
    }

    if (!wsmod_hook_install_api(L"kernel32.dll", "GetCommandLineW",
                                (void*)get_command_line_detour, (void**)&g_real_get_command_line)) {
        return false;
    }

    wsmod_log("server: the game will see command line: %ls", g_rewritten);
    return true;
}
