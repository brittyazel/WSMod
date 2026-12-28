// address_wait.c - WaitOnAddress and WakeByAddressAll, looked up (see address_wait.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "address_wait.h"

#include <windows.h>

#include <stddef.h>

/// WaitOnAddress.
typedef BOOL WINAPI WaitOnAddressFunction(volatile void* address, void* compare, SIZE_T size, DWORD timeout_ms);

/// WakeByAddressAll.
typedef void WINAPI WakeByAddressAllFunction(void* address);

static WaitOnAddressFunction* g_wait;
static WakeByAddressAllFunction* g_wake;

/// Looks them up in the two DLLs that can have them.
bool wsmod_address_wait_find() {
    static const wchar_t* const MODULES[] = {L"kernelbase.dll", L"api-ms-win-core-synch-l1-2-0.dll"};
    for (size_t index = 0; index < sizeof MODULES / sizeof MODULES[0] && (!g_wait || !g_wake); index++) {
        HMODULE module = GetModuleHandleW(MODULES[index]);
        if (module == nullptr) {
            module = LoadLibraryW(MODULES[index]);
        }
        if (module != nullptr) {
            g_wait = (WaitOnAddressFunction*)(void*)GetProcAddress(module, "WaitOnAddress");
            g_wake = (WakeByAddressAllFunction*)(void*)GetProcAddress(module, "WakeByAddressAll");
        }
    }
    return g_wait && g_wake;
}

/// Passes the wait on.
void wsmod_address_wait(_Atomic uint32_t* address, uint32_t seen, const int32_t timeout_ms) {
    (void)g_wait(address, &seen, sizeof seen, timeout_ms < 0 ? INFINITE : (DWORD)timeout_ms);
}

/// Passes the wake on.
void wsmod_address_wake(_Atomic uint32_t* address) {
    g_wake((void*)address);
}
