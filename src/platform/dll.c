// dll.c - loading a DLL and finding its exports
//
// Thin wrappers over LoadLibraryA and GetProcAddress.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "dll.h"

#include <windows.h>

/// Loads the DLL with LoadLibraryA and reports GetLastError if it fails.
WSModDll* wsmod_dll_load(const char* path, unsigned long* error) {
    const HMODULE module = LoadLibraryA(path);
    if (!module && error) {
        *error = GetLastError();
    }
    return (WSModDll*)module;
}

/// Looks the name up with GetProcAddress and returns it as a plain pointer.
void* wsmod_dll_export(WSModDll* dll, const char* name) {
    return (void*)GetProcAddress((HMODULE)dll, name);
}
