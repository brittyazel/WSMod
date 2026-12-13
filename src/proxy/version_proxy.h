// version_proxy - makes our DLL a transparent stand-in for the system VERSION.dll.
//
// The game imports three VERSION.dll functions, so dropping a DLL of that name in the
// game folder gets it loaded first. Every export forwards to the real system DLL,
// which is loaded by full path (it can never resolve back to us).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_VERSION_PROXY_H
#define WSMOD_VERSION_PROXY_H

/// Call once from DllMain. Refuse to load the DLL if it fails: the game cannot run without the real
/// VERSION.dll.
///
/// @return False if the real DLL cannot be loaded.
[[nodiscard]] bool wsmod_version_proxy_init();

#endif
