// dllmain.c - DLL entry for the VERSION.dll proxy. Deliberately tiny: it must not do real work
// while the Windows loader lock is held. The mod system itself starts later, from
// the entry-point hook installed here (see features/startup.c).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "dllmain.h"

#include "../features/startup.h"
#include "../platform/log.h"
#include "version_proxy.h"

#include <windows.h>

/// On attach, opens the log, loads the real VERSION.dll (without which the game cannot run, so failure
/// refuses the load) and installs the entry-point hook; other events do nothing. Real work waits until
/// the entry point runs (see features/startup.c).
BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, [[maybe_unused]] LPVOID reserved) {
    if (reason != DLL_PROCESS_ATTACH) {
        return TRUE;
    }

    DisableThreadLibraryCalls(self); // we do not need per-thread notifications
    wsmod_log_init();
    wsmod_log("proxy attached");

    if (!wsmod_version_proxy_init()) {
        return FALSE; // the game cannot run without VERSION.dll
    }
    wsmod_startup_install();
    return TRUE;
}
