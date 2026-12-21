// dxvk_load - DXVK from the game folder
//
// WildStar loads d3d11.dll and dxgi.dll by their full path in the system folder (FUN_140276670, build 16042:
// GetSystemDirectoryW, then LoadLibraryW), so a copy of DXVK's in the game folder is not used by the game, though a
// load by name alone (WSMod's own hooks', DXVK's d3d11.dll's of dxgi.dll) finds it first. When both of DXVK's DLLs are
// in the game folder, this has the game's loads of the system's take them instead (platform/dll: both or neither, and
// neither if one cannot be loaded, such as a 32-bit copy), so the game, its DXVK and WSMod's hooks all use the same
// two. With only one of them there it changes nothing: DXVK's d3d11.dll needs its own dxgi.dll, and a dxgi.dll alone
// is usually another tool's (an overlay's).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DXVK_LOAD_H
#define WSMOD_DXVK_LOAD_H

/// Call once at startup, before anything loads d3d11.dll or dxgi.dll (the features' D3D11 hooks do): if both are in
/// the game folder, the game's loads of the system's load them instead. Logs what it found and did.
void wsmod_dxvk_load_install();

#endif
