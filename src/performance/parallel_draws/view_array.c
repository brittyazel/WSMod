// view_array.c - a texture's list of views, lengthened once (see view_array.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "view_array.h"

/// Reads the count before the array's address: a thread lengthening the array writes them the other way around, so a
/// count that covers `mip` comes with the array that has it.
bool wsmod_view_array_made(const WSModViewArray* array, const uint32_t mip) {
    const uint64_t count = __atomic_load_n(&array->count, __ATOMIC_ACQUIRE);
    if (mip >= count) {
        return false;
    }
    void* const* views = __atomic_load_n(&array->views, __ATOMIC_ACQUIRE);
    return views && __atomic_load_n(&views[mip], __ATOMIC_ACQUIRE) != nullptr;
}

/// Grows only an array the getter would grow, and only for a mip level that fits the slots.
void wsmod_view_array_reserve(WSModViewArray* array, const uint32_t mip, WSModViewArrayGrow* grow) {
    if (mip >= array->count && mip < WSMOD_VIEW_ARRAY_SLOTS) {
        grow(array, WSMOD_VIEW_ARRAY_SLOTS);
    }
}
