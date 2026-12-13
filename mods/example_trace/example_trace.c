/*
 * example_trace - the smallest useful mod: hook one function and log its calls.
 *
 * It is a template. The hooked function is chosen at build time (-DTRACE_RVA=0x...)
 * and is assumed to have the signature  int f(int, int);  change `Traced` and
 * `trace_detour` to match the real target's signature and calling convention
 * (x64 Windows has one: arguments in RCX, RDX, R8, R9, then the stack).
 *
 * Build:  make mod-example TRACE_RVA=0x34a3a0
 */
#include "../../include/wsmod_api.h"

#ifndef TRACE_RVA
#define TRACE_RVA 0
#endif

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
 * installs the hook at TRACE_RVA. Returns false (the loader logs it) if the API version is not
 * the one this mod was built against, no RVA was configured, or the hook cannot be installed. */
WSMOD_EXPORT bool WsModInit(const WsModApi *api)
{
    g_api = api;
    if (api->version != WSMOD_API_VERSION) return false;
    if (TRACE_RVA == 0) {
        api->log("example_trace: built without TRACE_RVA, nothing to hook");
        return false;
    }
    return api->hook_install(TRACE_RVA, (void *)trace_detour, (void **)&g_original);
}
