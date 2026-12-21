// startup - decides WHEN the mod system starts.
//
// Doing real work inside DllMain is unsafe (the Windows loader lock is held and
// other DLLs are not initialised yet). Instead the proxy only hooks the game's
// entry point; when the game then starts running, the hook sets up DXVK from the game folder if it is there, runs the
// shipped features (the lists in features/registry.c, performance/registry.c and graphics/registry.c), loads the mods,
// and finally
// continues into the real entry point. This is the one place that orders core machinery and features,
// so it may know both.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_STARTUP_H
#define WSMOD_STARTUP_H

/// Call from DllMain. It is safe there: it only installs a hook, and does nothing unless the host exe is the
/// game. Every failure is logged and leaves the game unmodified.
void wsmod_startup_install();

#endif
