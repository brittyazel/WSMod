/*
 * loader - decides WHEN the mod system starts.
 *
 * Doing real work inside DllMain is unsafe (the Windows loader lock is held and
 * other DLLs are not initialised yet). Instead the proxy only hooks the game's
 * entry point; when the game then starts running, the hook applies the patch
 * manifest, loads the mods, and finally continues into the real entry point.
 *
 * SPDX-License-Identifier: MIT
 * Part of WildStar-Mod-Loader. See the LICENSE file in the repository root.
 */

#ifndef WSMOD_LOADER_H
#define WSMOD_LOADER_H

/* Installs the entry-point hook if the host exe is the game. Safe to call from DllMain;
 * every failure is logged and leaves the game running unmodified. */
void wsmod_loader_install(void);

#endif
