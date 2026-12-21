// dxvk_load.c - DXVK from the game folder (see dxvk_load.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "dxvk_load.h"

#include "../platform/dll.h"
#include "../platform/files.h"
#include "../platform/log.h"

/// DXVK's DLLs that WildStar loads from the system folder.
static const char* const DLLS[] = {"d3d11.dll", "dxgi.dll"};
static constexpr size_t DLL_COUNT = sizeof DLLS / sizeof DLLS[0];

/// Looks for each DLL in the game folder; with all of them there, has platform/dll swap them for the system's (all or
/// none), else says which one is there alone (nothing when neither is).
void wsmod_dxvk_load_install() {
    size_t found = 0;
    const char* present = nullptr;
    for (size_t i = 0; i < DLL_COUNT; i++) {
        char path[WSMOD_MAX_PATH];
        if (wsmod_files_install_path(DLLS[i], path, sizeof path) && wsmod_files_exists(path)) {
            found++;
            present = DLLS[i];
        }
    }
    if (found == 0) {
        return;
    }
    if (found < DLL_COUNT) {
        wsmod_log("dxvk_load: only %s is in the game folder, not DXVK's pair (d3d11.dll and dxgi.dll): the game loads "
                  "the system's", present);
        return;
    }
    if (wsmod_dll_use_game_folder_copies(DLLS, DLL_COUNT)) {
        wsmod_log("dxvk_load: the game loads d3d11.dll and dxgi.dll from its own folder (DXVK's) instead of the "
                  "system's");
    }
}
