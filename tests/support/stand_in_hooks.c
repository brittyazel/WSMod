// stand_in_hooks.c - wsmod_hook_list_add for the tests of features that hook several functions as one
//
// Linked, it takes the place of platform/hook's: it only collects, and the test's own wsmod_hook_list_install gets the
// list.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "platform/hook.h"

/// Adds it.
void wsmod_hook_list_add(WSModHookList* list, const uint32_t rva, void* detour, void** original) {
    const WSModHookTarget target = {.rva = rva, .detour = detour, .original = original};
    list->targets[list->count] = target;
    list->count++;
}
