// hook.c - function detours
//
// The only file in the loader that names the detour engine (MinHook); everything else calls the
// wsmod_hook_* functions, so the engine can be swapped here alone.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "hook.h"

#include "game/image.h"
#include "log.h"

#include <MinHook.h>

/// Initialises MinHook, treating 'already initialised' as success.
bool wsmod_hook_init() {
    const MH_STATUS status = MH_Initialize();
    if (status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) {
        wsmod_log("hook: MH_Initialize failed: %s", MH_StatusToString(status));
        return false;
    }
    return true;
}

/// Enables a hook MinHook has just created; if that fails, removes it again, so a later attempt on the same target
/// is not refused as already created.
///
/// @param status  What creating the hook returned.
/// @param target  The hooked function.
/// @return MH_OK, or why the hook is not in place.
static MH_STATUS enable_created(MH_STATUS status, void* target) {
    if (status != MH_OK) {
        return status;
    }
    status = MH_EnableHook(target);
    if (status != MH_OK) {
        MH_RemoveHook(target);
    }
    return status;
}

/// Resolves the RVA to an address, creates the MinHook detour and enables it.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    void* target = wsmod_game_image_rva_to_ptr(rva, 1);
    if (!target) {
        wsmod_log("hook: rva 0x%X is outside the image", rva);
        return false;
    }

    const MH_STATUS status = enable_created(MH_CreateHook(target, detour, original), target);
    if (status != MH_OK) {
        wsmod_log("hook: rva 0x%X failed: %s", rva, MH_StatusToString(status));
        return false;
    }
    wsmod_log("hook: rva 0x%X -> %p", rva, detour);
    return true;
}

/// Finds the export by module and function name, creates the MinHook detour and enables it.
bool wsmod_hook_install_api(const wchar_t* module, const char* function, void* detour, void** original) {
    if (!LoadLibraryW(module)) {
        // a reference the process keeps; MinHook finds only DLLs that are loaded
        wsmod_log("hook: %s failed: its DLL could not be loaded (error %lu)", function, GetLastError());
        return false;
    }
    void* target = nullptr;
    const MH_STATUS status = enable_created(MH_CreateHookApiEx(module, function, detour, original, &target), target);
    if (status != MH_OK) {
        wsmod_log("hook: %s failed: %s", function, MH_StatusToString(status));
        return false;
    }
    wsmod_log("hook: %s -> %p", function, detour);
    return true;
}

/// Creates the MinHook detour at the given address and enables it.
bool wsmod_hook_install_address(void* target, const char* name, void* detour, void** original) {
    if (!target) {
        wsmod_log("hook: %s has no address", name);
        return false;
    }
    const MH_STATUS status = enable_created(MH_CreateHook(target, detour, original), target);
    if (status != MH_OK) {
        wsmod_log("hook: %s at %p failed: %s", name, target, MH_StatusToString(status));
        return false;
    }
    wsmod_log("hook: %s at %p -> %p", name, target, detour);
    return true;
}
