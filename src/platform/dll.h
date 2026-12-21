// dll - loading a DLL and finding its exports
//
// The mod loader uses it to load each mod by its path and look up its WSModInit export without touching the
// Windows API itself; core/dxvk_load, to have the process load a DLL of the game folder where it loads a system DLL by
// its full path.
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

/// Call once to have the process load, wherever it loads one of the system DLLs `names` by its full path in the
/// system folder (as WildStar loads d3d11.dll and dxgi.dll), the file of that name in the game's folder instead: all
/// of them, or none. Each is loaded from the game's folder here first, so one that cannot be (a 32-bit copy, say)
/// leaves everything as it was, and the others are let go again. Hooks LoadLibraryW; a load by name alone is left to
/// Windows' search, which looks in the game's folder first anyway. Logs what fails, and the first load of each it
/// swaps.
///
/// @param names  The DLLs' file names, such as "d3d11.dll".
/// @param count  How many; at most 4.
/// @return False if any could not be swapped (logged): then none is.
[[nodiscard]] bool wsmod_dll_use_game_folder_copies(const char* const* names, size_t count);

#endif
