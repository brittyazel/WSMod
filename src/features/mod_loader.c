// mod_loader.c - loading mod DLLs
//
// Finds *.dll in wsmod\mods, loads each in name order, and calls its WsModInit with the WsModApi
// table (include/wsmod_api.h). One failing mod never stops the others.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "mod_loader.h"

#include "../../include/wsmod_api.h"
#include "../platform/hook.h"
#include "../platform/game_image.h"
#include "../platform/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

constexpr int MAX_MODS = 64;

// api_rva_to_ptr: the WsModApi.rva_to_ptr entry that mods call (forwards to the image module).
static void* api_rva_to_ptr(uint32_t rva, size_t length) {
    return wsmod_game_image_rva_to_ptr(rva, length);
}

// Mods keep the pointer they are given, so the table must live as long as the process.
static const WsModApi* api_table() {
    static WsModApi api;
    api.version = WSMOD_API_VERSION;
    api.struct_size = sizeof api;
    api.image_base = wsmod_game_image_base();
    api.log = wsmod_log;
    api.rva_to_ptr = api_rva_to_ptr;
    api.hook_install = wsmod_hook_install;
    return &api;
}

// compare_names: qsort callback, case-insensitive, so mods load in a predictable order.
static int compare_names(const void* a, const void* b) {
    return _stricmp((const char*)a, (const char*)b);
}

// File names of the DLLs in `folder`, sorted. Returns the count.
static size_t list_dlls(const char* folder, char names[MAX_MODS][MAX_PATH]) {
    char pattern[MAX_PATH];
    WIN32_FIND_DATAA found;
    size_t count = 0;

    snprintf(pattern, sizeof pattern, "%s\\*.dll", folder);
    HANDLE find = FindFirstFileA(pattern, &found);
    if (find == INVALID_HANDLE_VALUE) {
        return 0;
    }
    do {
        if (count < MAX_MODS && !(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            strcpy(names[count++], found.cFileName);
        }
    }
    while (FindNextFileA(find, &found));

    FindClose(find);

    qsort(names, count, MAX_PATH, compare_names);
    return count;
}

// load_one: loads one mod DLL, finds its WsModInit export and calls it with the API.
// Logs and returns false at the first thing that goes wrong; one bad mod never stops the others.
static bool load_one(const char* path, const char* name, const WsModApi* api) {
    HMODULE module = LoadLibraryA(path);
    if (!module) {
        wsmod_log("mod '%s': LoadLibrary failed (error %lu)", name, GetLastError());
        return false;
    }
    WsModInitFn init = (WsModInitFn)(void*)GetProcAddress(module, "WsModInit");
    if (!init) {
        wsmod_log("mod '%s': no WsModInit export, skipped", name);
        return false;
    }
    if (!init(api)) {
        wsmod_log("mod '%s': WsModInit reported failure", name);
        return false;
    }
    wsmod_log("mod '%s': initialised", name);
    return true;
}

// wsmod_mods_load_all: loads every *.dll in wsmod\mods in name order. A missing folder is normal
// (no mods). Returns how many mods initialised successfully.
size_t wsmod_mods_load_all() {
    static char names[MAX_MODS][MAX_PATH]; // static: 16 KB is too much for the stack
    char folder[MAX_PATH], path[MAX_PATH];
    const WsModApi* api = api_table();
    size_t loaded = 0;

    if (!wsmod_game_image_directory(folder, sizeof folder)) {
        return 0;
    }
    strncat(folder, "\\wsmod\\mods", sizeof folder - strlen(folder) - 1);

    size_t count = list_dlls(folder, names);
    for (size_t i = 0; i < count; i++) {
        int n = snprintf(path, sizeof path, "%s\\%s", folder, names[i]);
        if (n < 0 || (size_t)n >= sizeof path) {
            wsmod_log("mod '%s': path too long, skipped", names[i]);
            continue;
        }
        if (load_one(path, names[i], api)) {
            loaded++;
        }
    }
    wsmod_log("mods: %zu of %zu initialised", loaded, count);
    return loaded;
}
