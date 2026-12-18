// hook - function detours: by RVA, by exported system function or by address.
//
// A thin wrapper over MinHook (libs/minhook). MinHook does the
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

/// Call once before installing any hook. Calling it again is harmless.
///
/// @return False if the engine cannot start.
[[nodiscard]] bool wsmod_hook_init();

/// Call to replace a game function with your own. Pass the target's RVA, and keep `*original` to call the
/// unmodified function from your detour.
///
/// @param rva       Offset of the target function from the image base.
/// @param detour    The replacement function.
/// @param original  Receives the trampoline: a pointer that calls the unmodified function.
/// @return False if the hook cannot be installed.
[[nodiscard]] bool wsmod_hook_install(uint32_t rva, void* detour, void** original);

/// Call to replace a function exported by a system DLL, e.g. (L"kernel32.dll", "GetCommandLineW"). Use it
/// instead of wsmod_hook_install when the target has no RVA in the game image. The DLL is loaded first if the game
/// has not loaded it yet (it is the same one the game loads later: d3d11.dll, DXVK's under Wine), so the hook is in
/// place before the game's first call.
///
/// @param module    Name of the DLL.
/// @param function  Name of the exported function.
/// @param detour    The replacement function.
/// @param original  Receives the trampoline: a pointer that calls the unmodified function.
/// @return False if the hook cannot be installed.
[[nodiscard]] bool wsmod_hook_install_api(const wchar_t* module, const char* function, void* detour, void** original);

/// Call to replace a function you only know by address, e.g. a method read from a COM object's vtable. Prefer the
/// other two when you can. The hook replaces the function itself, so it applies to every object that shares it, not
/// just the one the address came from.
///
/// @param target    The function to replace.
/// @param name      What it is, for the log.
/// @param detour    The replacement function.
/// @param original  Receives the trampoline: a pointer that calls the unmodified function.
/// @return False if the hook cannot be installed.
[[nodiscard]] bool wsmod_hook_install_address(void* target, const char* name, void* detour, void** original);

#endif
