// dll - loading a DLL and finding its exports
//
// The mod loader uses it to load each mod by its path and look up its WSModInit export without touching the
// Windows API itself; a feature, to call a system DLL's export (hook.c loads the DLLs it hooks itself).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DLL_H
#define WSMOD_DLL_H

#include <wchar.h>

/// A loaded DLL. Opaque: only the functions below look inside.
typedef struct WSModDll WSModDll;

/// Call to load a mod (or any DLL) by full path. The DLLs it needs are looked for in its own folder first. Keep the
/// handle to look up its exports; there is no unload.
///
/// @param path   Full path of the DLL.
/// @param error  Receives the Windows error code on failure. May be nullptr.
/// @return The loaded DLL, or nullptr on failure.
[[nodiscard]] WSModDll* wsmod_dll_load(const char* path, unsigned long* error);

/// Call to find an export of a DLL loaded with wsmod_dll_load, then cast the result to the real function type.
///
/// @param dll   A DLL from wsmod_dll_load.
/// @param name  The export's name.
/// @return The export's address, or nullptr if the DLL has none. The caller casts it to the right type.
[[nodiscard]] void* wsmod_dll_export(WSModDll* dll, const char* name);

/// Call to find an export of a system DLL by its name, such as (L"winhttp.dll", "WinHttpSetTimeouts"), to call it.
/// The DLL is loaded if the game has not loaded it yet, and stays loaded.
///
/// @param module  The DLL's name.
/// @param name    The export's name.
/// @return The export's address, or nullptr if the DLL cannot be loaded or has none. The caller casts it.
[[nodiscard]] void* wsmod_dll_system_export(const wchar_t* module, const char* name);

#endif
