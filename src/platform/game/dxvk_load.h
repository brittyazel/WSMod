// dxvk_load - the game on DXVK from its own folder or from wsmod\mods
//
// WildStar loads dxgi.dll and d3d11.dll by their full path in the system folder (FUN_140276670, build 16042): it asks
// GetSystemDirectoryW for the folder, appends the DLL's name and calls LoadLibraryW. So copies of DXVK's in the game
// folder are not used by the game, though a load by name alone finds them first (WSMod's own D3D11 hooks', or the
// system d3d11.dll's import of dxgi.dll, which then runs the system's Direct3D 11 on DXVK's DXGI).
//
// DXVK's pair is looked for in two folders, in this order: the game folder (where players copy it by hand) and
// wsmod\mods (where an add-on installer puts every DLL it installs, mods and DXVK alike; core/mod_names keeps the mod
// loader from loading DXVK's there as mods). The two DLLs are always taken from one folder. In a folder with only one
// of them, or one that is not a 64-bit DLL, they are not used, and the log says why: DXVK's d3d11.dll needs its own
// dxgi.dll, and a dxgi.dll alone is usually another tool's (an overlay's). Nothing is done when neither folder has any.
//
// With a pair found, this loads both DLLs by their full path, dxgi.dll first, before any of WSMod's features hooks
// them: from then on a load by name alone (WSMod's hooks', DXVK's d3d11.dll's import of dxgi.dll) gets these, as
// Windows reuses a loaded DLL of that name, and the game's own load by full path gets the same ones. Without it, a
// pair in wsmod\mods, a folder Windows does not search, would leave WSMod's hooks on the system's DLLs. Then it hooks
// GetSystemDirectoryW and answers the game's two calls before those loads alone (told apart by their return
// addresses, their bytes checked first) with that folder; every other caller gets the system folder. DXVK reads its
// settings from dxvk.conf in the game's working folder: for a pair in wsmod\mods with a dxvk.conf beside it, the
// DXVK_CONFIG_FILE environment variable names that one instead, unless it is set already.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_DXVK_LOAD_H
#define WSMOD_GAME_DXVK_LOAD_H

/// Call once at startup, before the game loads DirectX (it does when it makes its device, long after its entry
/// point) and before any feature hooks dxgi.dll or d3d11.dll: if DXVK's 64-bit dxgi.dll and d3d11.dll are both in the
/// game folder, or else both in wsmod\mods, the game loads them from there. Logs what it found and did.
void wsmod_game_dxvk_load_install();

#endif
