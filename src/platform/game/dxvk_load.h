// dxvk_load - the game on DXVK from its own folder
//
// WildStar loads dxgi.dll and d3d11.dll by their full path in the system folder (FUN_140276670, build 16042): it asks
// GetSystemDirectoryW for the folder, appends the DLL's name and calls LoadLibraryW. So copies of DXVK's in the game
// folder are not used by the game, though a load by name alone finds them first (WSMod's own D3D11 hooks', or the
// system d3d11.dll's import of dxgi.dll, which then runs the system's Direct3D 11 on DXVK's DXGI). When both of
// DXVK's DLLs are in the game folder, and both are 64-bit DLLs, this hooks GetSystemDirectoryW and answers the game's
// two calls before those loads alone (told apart by their return addresses, their bytes checked first) with the
// game's folder, so the game's own code loads them from there; every other caller gets the system folder. With only
// one there, or one that is not a 64-bit DLL, it changes nothing and says why: DXVK's d3d11.dll needs its own
// dxgi.dll, and a dxgi.dll alone is usually another tool's (an overlay's). Nothing is done when neither is there.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_DXVK_LOAD_H
#define WSMOD_GAME_DXVK_LOAD_H

/// Call once at startup, before the game loads DirectX (it does when it makes its device, long after its entry
/// point): if DXVK's 64-bit dxgi.dll and d3d11.dll are both in the game folder, the game loads them from there. Logs
/// what it found and did.
void wsmod_game_dxvk_load_install();

#endif
