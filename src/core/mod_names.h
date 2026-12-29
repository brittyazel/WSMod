// mod_names - which DLLs in wsmod\mods are never loaded as mods
//
// wsmod\mods may hold DXVK as well as mods (an add-on installer puts every DLL it installs there): DXVK's DLLs are
// loaded by platform/game/dxvk_load, as the game's Direct3D, and must never be loaded as mods. Pure text checks, so
// they are tested on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_MOD_NAMES_H
#define WSMOD_MOD_NAMES_H

/// Call with the file name of a DLL found in wsmod\mods (the name alone, not its path) before loading it as a mod.
/// The names are those of Direct3D's and DXGI's own DLLs, which DXVK replaces: d3d8.dll, d3d9.dll, d3d10core.dll,
/// d3d11.dll, and dxgi.dll, in any letter case.
///
/// @param file_name  The DLL's file name, such as `d3d11.dll`.
/// @return True if the mod loader must never load it.
[[nodiscard]] bool wsmod_mod_names_never_loaded(const char* file_name);

#endif
