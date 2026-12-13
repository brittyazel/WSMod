// dllmain - the DLL entry point Windows calls when the game loads this proxy
//
// Nothing in our code calls DllMain: Windows does. Declaring it here gives the definition in dllmain.c a
// prior declaration, so -Wmissing-prototypes can still flag any other function that is accidentally public.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DLLMAIN_H
#define WSMOD_DLLMAIN_H

#include <windows.h>

/// Not called by our code: Windows calls it when the game loads this DLL. Return FALSE to refuse the load.
///
/// @param self      This DLL's handle.
/// @param reason    Why Windows is calling.
/// @param reserved  Unused.
/// @return FALSE refuses to load the DLL.
BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID reserved);

#endif // WSMOD_DLLMAIN_H
