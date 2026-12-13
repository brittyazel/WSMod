// hook.c - function detours
//
// The only file in the loader that names the detour engine (MinHook); everything else calls the
// wsmod_hook_* functions, so the engine can be swapped here alone.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "hook.h"

#include "game_image.h"
#include "log.h"

#include <MinHook.h>

/// Starts the detour engine. Safe to call more than once.
bool wsmod_hook_init() {
    MH_STATUS status = MH_Initialize();
    if (status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) {
        wsmod_log("hook: MH_Initialize failed: %s", MH_StatusToString(status));
        return false;
    }
    return true;
}

/// Detours a function in the game image. The hook is enabled immediately.
bool wsmod_hook_install(uint32_t rva, void* detour, void** original) {
    void* target = wsmod_game_image_rva_to_ptr(rva, 1);
    if (!target) {
        wsmod_log("hook: rva 0x%X is outside the image", rva);
        return false;
    }

    MH_STATUS status = MH_CreateHook(target, detour, original);
    if (status == MH_OK) {
        status = MH_EnableHook(target);
    }
    if (status != MH_OK) {
        wsmod_log("hook: rva 0x%X failed: %s", rva, MH_StatusToString(status));
        return false;
    }
    wsmod_log("hook: rva 0x%X -> %p", rva, detour);
    return true;
}

/// Detours an exported function of a loaded system DLL, e.g. (L"kernel32.dll", "GetCommandLineW").
bool wsmod_hook_install_api(const wchar_t* module, const char* function, void* detour, void** original) {
    // Like wsmod_hook_install, but the target is found by module and function name instead of by RVA.
    void* target = nullptr;
    MH_STATUS status = MH_CreateHookApiEx(module, function, detour, original, &target);
    if (status == MH_OK) {
        status = MH_EnableHook(target);
    }
    if (status != MH_OK) {
        wsmod_log("hook: %s failed: %s", function, MH_StatusToString(status));
        return false;
    }
    wsmod_log("hook: %s -> %p", function, detour);
    return true;
}
