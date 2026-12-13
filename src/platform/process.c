// process.c - the process's command line, and whether we run under Wine
//
// Plain facts about the process. Changing what the game sees is a feature's job, not done here.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "process.h"

#include <windows.h>

/// Returns what GetCommandLineW reports.
const wchar_t* wsmod_process_command_line() {
    return GetCommandLineW();
}

/// Reports whether ntdll exports wine_get_version, which only Wine's ntdll does.
bool wsmod_process_is_wine() {
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    return ntdll && GetProcAddress(ntdll, "wine_get_version") != nullptr;
}
