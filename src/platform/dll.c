// dll.c - loading a DLL and finding its exports
//
// Thin wrappers over LoadLibraryA and GetProcAddress.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "dll.h"

#include <windows.h>

// wsmod_dll_load: LoadLibraryA by full path; reports GetLastError when it fails.
WsmodDll* wsmod_dll_load(const char* path, unsigned long* error) {
    HMODULE module = LoadLibraryA(path);
    if (!module && error) {
        *error = GetLastError();
    }
    return (WsmodDll*)module;
}

// wsmod_dll_export: GetProcAddress, returned as a plain pointer so callers need no Windows types.
void* wsmod_dll_export(WsmodDll* dll, const char* name) {
    return (void*)GetProcAddress((HMODULE)dll, name);
}
