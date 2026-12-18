// dll.c - loading a DLL and finding its exports
//
// Thin wrappers over LoadLibraryExA and GetProcAddress.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "dll.h"

#include <windows.h>

/// Loads the DLL and reports GetLastError if it fails. LOAD_WITH_ALTERED_SEARCH_PATH looks for the DLLs it needs
/// in its own folder first (a mod's own helpers, or a C++ runtime shipped beside it), not only the game's.
WSModDll* wsmod_dll_load(const char* path, unsigned long* error) {
    const HMODULE module = LoadLibraryExA(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module && error) {
        *error = GetLastError();
    }
    return (WSModDll*)module;
}

/// Loads the DLL by name (from the system's search path, as the game does), then looks the export up.
void* wsmod_dll_system_export(const wchar_t* module, const char* name) {
    const HMODULE loaded = LoadLibraryW(module);
    return loaded ? (void*)GetProcAddress(loaded, name) : nullptr;
}

/// Looks the name up with GetProcAddress and returns it as a plain pointer.
void* wsmod_dll_export(WSModDll* dll, const char* name) {
    return (void*)GetProcAddress((HMODULE)dll, name);
}
