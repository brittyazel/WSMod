/*
 * example_trace - the smallest useful mod: hook one function and log its calls.
 *
 * It is a template. The hooked function is chosen at run time by the environment variable
 * WSMOD_TRACE_RVA (an RVA such as 0x34a3a0) and is assumed to have the signature  int f(int, int);  change `Traced` and
 * `trace_detour` to match the real target's signature and calling convention
 * (x64 Windows has one: arguments in RCX, RDX, R8, R9, then the stack).
 *
 * Build:  meson compile -C build         (produces build/mods/example_trace.dll)
 * Use:    set WSMOD_TRACE_RVA=0x34a3a0 before starting the program
 *
 * SPDX-License-Identifier: MIT
 * Part of WildStar-Mod-Loader. See the LICENSE file in the repository root.
 */

#include "../../include/wsmod_api.h"

#include <stdlib.h>

typedef int (*Traced)(int, int);

static const WsModApi *g_api;
static Traced          g_original; /* trampoline to the unmodified function */

/* trace_detour: replacement for the hooked function. Calls the original through the trampoline,
 * logs the arguments and result, and returns the result unchanged (a pure observer). */
static int trace_detour(int a, int b)
{
    int result = g_original(a, b);
    g_api->log("example_trace: f(%d, %d) -> %d", a, b, result);
    return result;
}

/* WsModInit: the mod entry point, called once by the loader at startup. Keeps the API pointer and
 * installs the hook at the RVA in WSMOD_TRACE_RVA. Returns false (the loader logs it) if the API
 * version is not the one this mod was built against, no RVA was configured, or the hook cannot be
 * installed. */
WSMOD_EXPORT bool WsModInit(const WsModApi *api)
{
    g_api = api;
    if (api->version != WSMOD_API_VERSION) return false;
    const char *text = getenv("WSMOD_TRACE_RVA");
    unsigned long rva = text ? strtoul(text, NULL, 0) : 0;
    if (rva == 0) {
        api->log("example_trace: WSMOD_TRACE_RVA is not set, nothing to hook");
        return false;
    }
    return api->hook_install((uint32_t)rva, (void *)trace_detour, (void **)&g_original);
}
