// mod_loader.h - loading mod DLLs
//
// Loads every mod DLL from <game folder>\wsmod\mods and hands each the WSModApi table. Direct3D's DLL names
// (d3d8.dll, d3d9.dll, d3d10core.dll, d3d11.dll, dxgi.dll: core/mod_names) are never loaded as mods; DXVK's may be
// there, and platform/game/dxvk_load loads those as the game's Direct3D.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_MOD_LOADER_H
#define WSMOD_MOD_LOADER_H

#include <stddef.h>

/// Call once at startup to load every mod from `wsmod\mods`. A mod that fails is logged and skipped; the others
/// still load. Direct3D's DLL names are skipped and logged too. The result is how many succeeded.
///
/// @return How many mods initialised successfully. A missing folder is not an error.
size_t wsmod_mod_loader_load_all();

#endif
