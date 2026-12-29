// example_trace_c - the smallest useful mod: hook one function and log its calls.
//
// It is a template. The hooked function is chosen at run time by the environment variable
// WSMOD_TRACE_RVA (an RVA such as 0x34a3a0) and is assumed to have the signature  int f(int, int);  change `Traced` and
// `trace_detour` to match the real target's signature and calling convention
// (x64 Windows has one: arguments in RCX, RDX, R8, R9, then the stack).
//
// Build:  meson compile -C buildDir         (produces buildDir/example_trace_c.dll)
// Use:    set WSMOD_TRACE_RVA=0x34a3a0 before starting the program
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../include/wsmod_api.h"

#include <stdlib.h>

typedef int (*Traced)(int, int);

static const WSModApi* g_api;
static Traced g_original; // trampoline to the unmodified function

/// Replacement for the hooked function. Calls the original through the trampoline, logs the arguments
/// and result, and returns the result unchanged (a pure observer).
///
/// @param first_argument   First argument of the hooked function.
/// @param second_argument  Second argument of the hooked function.
/// @return The original function's result.
static int trace_detour(const int first_argument, const int second_argument) {
    const int result = g_original(first_argument, second_argument);
    g_api->log("example_trace_c: f(%d, %d) -> %d", first_argument, second_argument, result);
    return result;
}

/// The mod's entry point, called once by the loader on the main thread before the game starts: keeps the API pointer,
/// checks the API version, and installs the hook at the RVA in WSMOD_TRACE_RVA.
///
/// @param api  The loader's functions; valid for the life of the process, so it is kept.
/// @return False if the version is not the one this mod was built against, no RVA is set, or the hook cannot be
///         installed (the loader logs it; the game still starts).
WSMOD_EXPORT bool WSModInit(const WSModApi* api) {
    g_api = api;
    if (api->version != WSMOD_API_VERSION) {
        return false;
    }
    const char* text = getenv("WSMOD_TRACE_RVA");
    const unsigned long rva = text ? strtoul(text, nullptr, 0) : 0;
    if (rva == 0) {
        api->log("example_trace_c: WSMOD_TRACE_RVA is not set, nothing to hook");
        return false;
    }
    return api->hook_install((uint32_t)rva, (void*)trace_detour, (void**)&g_original);
}
