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

/// Initializes MinHook, treating 'already initialized' as success.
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

/// Resolves the RVA to an address, creates the MinHook detour, and enables it.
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

/// Finds the export in the module LoadLibraryW gives for the name or path (asking for it by name again could find
/// another DLL of that name), creates the MinHook detour, and enables it.
bool wsmod_hook_install_api(const wchar_t* module, const char* function, void* detour, void** original) {
    const HMODULE loaded = LoadLibraryW(module); // a reference the process keeps
    if (!loaded) {
        wsmod_log("hook: %s failed: %ls could not be loaded (error %lu)", function, module, GetLastError());
        return false;
    }
    void* target = (void*)GetProcAddress(loaded, function);
    if (!target) {
        wsmod_log("hook: %s failed: %ls does not export it", function, module);
        return false;
    }
    const MH_STATUS status = enable_created(MH_CreateHook(target, detour, original), target);
    if (status != MH_OK) {
        wsmod_log("hook: %s failed: %s", function, MH_StatusToString(status));
        return false;
    }
    wsmod_log("hook: %s in %ls -> %p", function, module, detour);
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

/// Appends the target, or marks the list overflowed when it is full.
void wsmod_hook_list_add(WSModHookList* list, const uint32_t rva, void* detour, void** original) {
    if (list->count >= WSMOD_HOOK_LIST_MAX) {
        list->overflowed = true;
        return;
    }
    const WSModHookTarget target = {.rva = rva, .detour = detour, .original = original};
    list->targets[list->count] = target;
    list->count++;
}

/// Takes out the hooks a list install made, the first `count` of `addresses`, and clears their trampolines, so the
/// game's code is as it was and nothing can call a freed trampoline.
///
/// @param list       The list being installed.
/// @param addresses  The hooked functions' addresses, in the list's order.
/// @param count      How many were made.
static void remove_made(const WSModHookList* list, void* const* addresses, const size_t count) {
    for (size_t i = 0; i < count; i++) {
        const MH_STATUS status = MH_RemoveHook(addresses[i]);
        if (status != MH_OK) {
            wsmod_log("hook: rva 0x%X could not be taken out again: %s", list->targets[i].rva,
                      MH_StatusToString(status));
        }
        *list->targets[i].original = nullptr;
    }
}

/// Creates every hook and queues it to be enabled, then enables them all at once with MH_ApplyQueued (one pause of
/// the other threads); on any failure, takes out every hook it made.
bool wsmod_hook_list_install(const WSModHookList* list, const char* owner) {
    if (list->overflowed) {
        wsmod_log("hook: %s's list holds more than %d hooks, none installed", owner, WSMOD_HOOK_LIST_MAX);
        return false;
    }
    void* addresses[WSMOD_HOOK_LIST_MAX];
    for (size_t i = 0; i < list->count; i++) {
        const WSModHookTarget* target = &list->targets[i];
        addresses[i] = wsmod_game_image_rva_to_ptr(target->rva, 1);
        if (!addresses[i]) {
            wsmod_log("hook: %s: rva 0x%X is outside the image, none installed", owner, target->rva);
            remove_made(list, addresses, i);
            return false;
        }
        MH_STATUS status = MH_CreateHook(addresses[i], target->detour, target->original);
        if (status == MH_OK) {
            status = MH_QueueEnableHook(addresses[i]);
            if (status != MH_OK) {
                MH_RemoveHook(addresses[i]);
            }
        }
        if (status != MH_OK) {
            wsmod_log("hook: %s: rva 0x%X failed: %s; none installed", owner, target->rva, MH_StatusToString(status));
            remove_made(list, addresses, i);
            return false;
        }
    }
    const MH_STATUS status = MH_ApplyQueued();
    if (status != MH_OK) {
        wsmod_log("hook: %s: enabling the %zu hooks failed: %s; none installed", owner, list->count,
                  MH_StatusToString(status));
        remove_made(list, addresses, list->count);
        return false;
    }
    for (size_t i = 0; i < list->count; i++) {
        wsmod_log("hook: rva 0x%X -> %p (%s)", list->targets[i].rva, list->targets[i].detour, owner);
    }
    return true;
}
