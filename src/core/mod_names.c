// mod_names.c - which DLLs in wsmod\mods are never loaded as mods (see mod_names.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "mod_names.h"

#include "../utils/text.h"

#include <stddef.h>

/// Direct3D's and DXGI's DLLs, which DXVK's releases replace. The game uses only d3d11.dll and dxgi.dll; the others
/// are in DXVK's releases too, so an installer that copies a whole release copies them as well.
static const char* const NEVER_LOADED[] = {"d3d8.dll", "d3d9.dll", "d3d10core.dll", "d3d11.dll", "dxgi.dll"};
static constexpr size_t NEVER_LOADED_COUNT = sizeof NEVER_LOADED / sizeof NEVER_LOADED[0];

/// Compares the name with each of the list's, ignoring letter case.
bool wsmod_mod_names_never_loaded(const char* file_name) {
    if (!file_name) {
        return false;
    }
    for (size_t i = 0; i < NEVER_LOADED_COUNT; i++) {
        if (wsmod_text_compare_nocase(file_name, NEVER_LOADED[i]) == 0) {
            return true;
        }
    }
    return false;
}
