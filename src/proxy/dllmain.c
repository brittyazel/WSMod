// dllmain.c - DLL entry for the VERSION.dll proxy. Deliberately tiny: it must not do real work
// while the Windows loader lock is held. The mod system itself starts later, from
// the entry-point hook installed here (see features/startup.c).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../features/startup.h"
#include "../platform/log.h"
#include "version_proxy.h"

#include <windows.h>

// Called by Windows, never by name from our code, so no header declares it; this prototype keeps
// -Wmissing-prototypes quiet about this one deliberately public function.

/// Entry point Windows calls when the game loads this DLL. Only the attachment event matters: it opens
/// the log, loads the real VERSION.dll (without which the game cannot run, so failure refuses to load)
/// and installs the entry-point hook. Real work waits until then (see features/startup.c).
///
/// @param self      This DLL's handle.
/// @param reason    Why Windows is calling.
/// @param reserved  Unused.
/// @return FALSE refuses to load the DLL.
BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID reserved);

/// Entry point Windows calls when the game loads this DLL. Only the attachment event matters: it opens
/// the log, loads the real VERSION.dll (without which the game cannot run, so failure refuses to load)
/// and installs the entry-point hook. Real work waits until then (see features/startup.c).
BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, [[maybe_unused]] LPVOID reserved) { // NOLINT(misc-use-internal-linkage)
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
