// dll - loading a DLL and finding its exports
//
// The one place the loader loads other DLLs. The mod loader uses it to load each mod and look up
// its WSModInit export without touching the Windows API itself.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DLL_H
#define WSMOD_DLL_H

// A loaded DLL. Opaque: only the functions below look inside.
typedef struct WSModDll WSModDll;

// Loads the DLL at the full `path`. NULL on failure, with the Windows error code in `*error`
// (`error` may be NULL). The DLL is never unloaded: mods stay for the life of the process.
[[nodiscard]] WSModDll* wsmod_dll_load(const char* path, unsigned long* error);

// Address of the export `name`, or NULL if the DLL has none. The caller casts it to the right type.
[[nodiscard]] void* wsmod_dll_export(WSModDll* dll, const char* name);

#endif
