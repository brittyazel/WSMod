// mod_loader.c - loading mod DLLs
//
// Finds *.dll in wsmod\mods, loads each in name order, and calls its WSModInit with the WSModApi
// table (include/wsmod_api.h). One failing mod never stops the others. DXVK's DLLs may be in the same folder
// (core/mod_names): those are never loaded here, whatever else happens, as platform/game/dxvk_load loads them as
// the game's Direct3D.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "mod_loader.h"

#include "mod_names.h"

#include "../../include/wsmod_api.h"
#include "../platform/dll.h"
#include "../platform/files.h"
#include "../platform/game/image.h"
#include "../platform/hook.h"
#include "../platform/log.h"
#include "../utils/text.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static constexpr int MAX_MODS = 64;

/// The WSModApi.rva_to_ptr entry that mods call; forwards to the game image module.
///
/// @param rva     Offset from the image base.
/// @param length  How many bytes the caller will access there.
/// @return The pointer, or nullptr if the range is outside the image.
static void* api_rva_to_ptr(const uint32_t rva, const size_t length) {
    return wsmod_game_image_rva_to_ptr(rva, length);
}

/// Builds the API table handed to every mod. Mods keep the pointer they are given, so the table lives as
/// long as the process.
///
/// @return The table.
static const WSModApi* api_table() {
    static WSModApi api;
    api.version = WSMOD_API_VERSION;
    api.struct_size = sizeof api;
    api.image_base = wsmod_game_image_base();
    api.log = wsmod_log;
    api.rva_to_ptr = api_rva_to_ptr;
    api.hook_install = wsmod_hook_install;
    api.hook_install_api = wsmod_hook_install_api;
    return &api;
}

/// qsort callback: compares two file names ignoring case, so mods load in a predictable order.
///
/// @param left   First file name.
/// @param right  Second file name.
/// @return Negative, zero or positive, like strcmp.
static int compare_names(const void* left, const void* right) {
    return wsmod_text_compare_nocase((const char*)left, (const char*)right);
}

/// Whether a file name ends in ".dll", in any case. Windows matches "*.dll" against short 8.3 names too, so a mod
/// renamed to "foo.dll_off" to switch it off (short name FOO~1.DLL) would otherwise still be found.
///
/// @param name  The file name.
/// @return True for a DLL.
static bool is_dll_name(const char* name) {
    const size_t length = strlen(name);
    return length > 4 && wsmod_text_compare_nocase(name + length - 4, ".dll") == 0;
}

/// Lists the DLLs in a folder, sorted by name.
///
/// @param folder  Full path of the folder.
/// @param names   Receives the file names.
/// @return How many names were stored.
static size_t list_dlls(const char* folder, char names[MAX_MODS][WSMOD_MAX_PATH]) {
    const size_t found = wsmod_files_list(folder, "*.dll", names, MAX_MODS);
    size_t count = 0;
    for (size_t i = 0; i < found; i++) {
        if (is_dll_name(names[i])) {
            memmove(names[count++], names[i], WSMOD_MAX_PATH);
        }
        else {
            wsmod_log("mods: skipped '%s', which is not named .dll", names[i]);
        }
    }
    if (found == (size_t)MAX_MODS) {
        wsmod_log("mods: wsmod\\mods holds %d or more DLLs; only %d are looked at", MAX_MODS, MAX_MODS);
    }
    qsort(names, count, WSMOD_MAX_PATH, compare_names);
    return count;
}

/// Loads one mod DLL, finds its WSModInit export and calls it with the API. Logs and stops at the first
/// thing that goes wrong; one bad mod never stops the others.
///
/// @param path  Full path of the mod DLL.
/// @param name  File name, for the log.
/// @param api   The API table to give the mod.
/// @return True if the mod initialised.
static bool load_one(const char* path, const char* name, const WSModApi* api) {
    unsigned long error = 0;
    WSModDll* dll = wsmod_dll_load(path, &error);
    if (!dll) {
        wsmod_log("mod '%s': LoadLibrary failed (error %lu)", name, error);
        return false;
    }
    const WSModInitFn init = (WSModInitFn)wsmod_dll_export(dll, "WSModInit");
    if (!init) {
        wsmod_log("mod '%s': no WSModInit export, skipped", name);
        return false;
    }
    if (!init(api)) {
        wsmod_log("mod '%s': WSModInit reported failure", name);
        return false;
    }
    wsmod_log("mod '%s': initialised", name);
    return true;
}

/// Lists the DLLs in `wsmod\mods`, sorts them by name, and loads each one but Direct3D's (core/mod_names) and calls
/// its WSModInit.
size_t wsmod_mod_loader_load_all() {
    static char names[MAX_MODS][WSMOD_MAX_PATH]; // static: 16 KB is too much for the stack
    char folder[WSMOD_MAX_PATH];
    char path[WSMOD_MAX_PATH];
    const WSModApi* api = api_table();
    size_t loaded = 0;

    if (!wsmod_game_image_directory(folder, sizeof folder)) {
        return 0;
    }
    strncat(folder, "\\wsmod\\mods", sizeof folder - strlen(folder) - 1);

    const size_t count = list_dlls(folder, names);
    size_t never_loaded = 0;
    for (size_t i = 0; i < count; i++) {
        if (wsmod_mod_names_never_loaded(names[i])) {
            // DXVK's: the game's Direct3D (platform/game/dxvk_load), never a mod
            wsmod_log("mods: '%s' is never loaded as a mod (a Direct3D DLL; DXVK's are loaded as the game's "
                      "Direct3D)", names[i]);
            never_loaded++;
            continue;
        }
        const int n = snprintf(path, sizeof path, "%s\\%s", folder, names[i]);
        if (n < 0 || (size_t)n >= sizeof path) {
            wsmod_log("mod '%s': path too long, skipped", names[i]);
            continue;
        }
        if (load_one(path, names[i], api)) {
            loaded++;
        }
    }
    wsmod_log("mods: %zu of %zu initialised", loaded, count - never_loaded);
    return loaded;
}
