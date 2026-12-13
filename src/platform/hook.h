// hook - function detours, by RVA.
//
// A thin wrapper over MinHook (toolchain/libsrc/dl_minhook). MinHook does the
// hard part: decoding instructions to find a safe patch length, relocating
// relative branches and RIP-relative operands into a trampoline. Keeping it
// behind this header means the rest of the loader never names MinHook, so the
// engine can be swapped without touching anything else.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_HOOK_H
#define WSMOD_HOOK_H

#include <stdint.h>
#include <wchar.h>

/// Starts the detour engine. Safe to call more than once.
///
/// @return False if the engine cannot start.
[[nodiscard]] bool wsmod_hook_init();

/// Detours a function in the game image. The hook is enabled immediately.
///
/// @param rva       Offset of the target function from the image base.
/// @param detour    The replacement function.
/// @param original  Receives the trampoline: a pointer that calls the unmodified function.
/// @return False if the hook cannot be installed.
[[nodiscard]] bool wsmod_hook_install(uint32_t rva, void* detour, void** original);

/// Detours an exported function of a loaded system DLL, e.g. (L"kernel32.dll", "GetCommandLineW").
///
/// @param module    Name of the loaded DLL.
/// @param function  Name of the exported function.
/// @param detour    The replacement function.
/// @param original  Receives the trampoline: a pointer that calls the unmodified function.
/// @return False if the hook cannot be installed.
[[nodiscard]] bool wsmod_hook_install_api(const wchar_t* module, const char* function, void* detour, void** original);

#endif
