// hook - function detours: by RVA, by exported system function, or by address.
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

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

/// The most hooks one list holds.
#define WSMOD_HOOK_LIST_MAX 48

/// One game function in a list to hook together.
typedef struct {
    uint32_t rva; ///< Offset of the target function from the image base.
    void* detour; ///< The replacement function.
    void** original; ///< Receives the trampoline: a pointer that calls the unmodified function.
} WSModHookTarget;

/// Game functions to hook as one (wsmod_hook_list_install): all of them, or none.
typedef struct {
    WSModHookTarget targets[WSMOD_HOOK_LIST_MAX]; ///< The first `count` are the list.
    size_t count;
    bool overflowed; ///< More were added than fit: the list is refused.
} WSModHookList;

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
/// has not loaded it yet, so the hook is in place before the game's first call. Name the DLL as the game loads it: by
/// name alone, one of that name in the game folder is found before the system's; by full path, only that one is.
///
/// @param module    The DLL's name, or its full path.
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

/// Call to add a game function to a list, for a feature whose hooks only work together. Start from a zeroed list
/// (`WSModHookList hooks = {};`); then wsmod_hook_list_install puts them all in at once.
///
/// @param list      The list.
/// @param rva       Offset of the target function from the image base.
/// @param detour    The replacement function.
/// @param original  Receives the trampoline, once the list is installed.
void wsmod_hook_list_add(WSModHookList* list, uint32_t rva, void* detour, void** original);

/// Call to hook every function of a list as one: they all take effect in the same instant (the other threads paused),
/// or, if any cannot be hooked, none does and the game's code is left as it was. Check the functions' bytes before.
///
/// @param list   The list, filled by wsmod_hook_list_add.
/// @param owner  Who hooks them, for the log (a feature's name).
/// @return False if any cannot be hooked (the reason is logged): none is.
[[nodiscard]] bool wsmod_hook_list_install(const WSModHookList* list, const char* owner);

#endif
