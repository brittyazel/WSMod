// dll.c - loading a DLL and finding its exports
//
// Thin wrappers over LoadLibraryA and GetProcAddress.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "dll.h"

#include <windows.h>

/// Loads a DLL. It is never unloaded: mods stay for the life of the process.
WSModDll* wsmod_dll_load(const char* path, unsigned long* error) {
    // LoadLibraryA by full path; reports GetLastError when it fails.
    HMODULE module = LoadLibraryA(path);
    if (!module && error) {
        *error = GetLastError();
    }
    return (WSModDll*)module;
}

/// Looks up an exported function.
void* wsmod_dll_export(WSModDll* dll, const char* name) {
    // GetProcAddress, returned as a plain pointer so callers need no Windows types.
    return (void*)GetProcAddress((HMODULE)dll, name);
}
