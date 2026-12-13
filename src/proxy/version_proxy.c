/*
 * version_proxy.c - the VERSION.dll forwarding layer
 *
 * Loads the real system VERSION.dll by full path and exports one typed wrapper per function, each
 * passing the call straight through, so the game cannot tell the proxy is there.
 *
 * SPDX-License-Identifier: MIT
 * Part of WildStar-Mod-Loader. See the LICENSE file in the repository root.
 */

#include "version_proxy.h"

#include "../core/log.h"

#include <windows.h>

/*
 * Everything below is the proxy proper: one typed wrapper per VERSION.dll export. They are written out in full (no macros)
 * so each is easy to read and to compare with <winver.h>. version.def maps the
 * exported name "X" to "proxy_X".
 */

typedef BOOL  (WINAPI *GetFileVersionInfoA_t)(LPCSTR, DWORD, DWORD, LPVOID);
typedef BOOL  (WINAPI *GetFileVersionInfoW_t)(LPCWSTR, DWORD, DWORD, LPVOID);
typedef BOOL  (WINAPI *GetFileVersionInfoExA_t)(DWORD, LPCSTR, DWORD, DWORD, LPVOID);
typedef BOOL  (WINAPI *GetFileVersionInfoExW_t)(DWORD, LPCWSTR, DWORD, DWORD, LPVOID);
typedef DWORD (WINAPI *GetFileVersionInfoSizeA_t)(LPCSTR, LPDWORD);
typedef DWORD (WINAPI *GetFileVersionInfoSizeW_t)(LPCWSTR, LPDWORD);
typedef DWORD (WINAPI *GetFileVersionInfoSizeExA_t)(DWORD, LPCSTR, LPDWORD);
typedef DWORD (WINAPI *GetFileVersionInfoSizeExW_t)(DWORD, LPCWSTR, LPDWORD);
typedef DWORD (WINAPI *VerFindFileA_t)(DWORD, LPCSTR, LPCSTR, LPCSTR, LPSTR, PUINT, LPSTR, PUINT);
typedef DWORD (WINAPI *VerFindFileW_t)(DWORD, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, PUINT, LPWSTR, PUINT);
typedef DWORD (WINAPI *VerInstallFileA_t)(DWORD, LPCSTR, LPCSTR, LPCSTR, LPCSTR, LPCSTR, LPSTR, PUINT);
typedef DWORD (WINAPI *VerInstallFileW_t)(DWORD, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, PUINT);
typedef DWORD (WINAPI *VerLanguageNameA_t)(DWORD, LPSTR, DWORD);
typedef DWORD (WINAPI *VerLanguageNameW_t)(DWORD, LPWSTR, DWORD);
typedef BOOL  (WINAPI *VerQueryValueA_t)(LPCVOID, LPCSTR, LPVOID *, PUINT);
typedef BOOL  (WINAPI *VerQueryValueW_t)(LPCVOID, LPCWSTR, LPVOID *, PUINT);

static struct {
    GetFileVersionInfoA_t       GetFileVersionInfoA;
    GetFileVersionInfoW_t       GetFileVersionInfoW;
    GetFileVersionInfoExA_t     GetFileVersionInfoExA;
    GetFileVersionInfoExW_t     GetFileVersionInfoExW;
    GetFileVersionInfoSizeA_t   GetFileVersionInfoSizeA;
    GetFileVersionInfoSizeW_t   GetFileVersionInfoSizeW;
    GetFileVersionInfoSizeExA_t GetFileVersionInfoSizeExA;
    GetFileVersionInfoSizeExW_t GetFileVersionInfoSizeExW;
    VerFindFileA_t              VerFindFileA;
    VerFindFileW_t              VerFindFileW;
    VerInstallFileA_t           VerInstallFileA;
    VerInstallFileW_t           VerInstallFileW;
    VerLanguageNameA_t          VerLanguageNameA;
    VerLanguageNameW_t          VerLanguageNameW;
    VerQueryValueA_t            VerQueryValueA;
    VerQueryValueW_t            VerQueryValueW;
} real;

/* Export name -> slot in `real`, used once to resolve everything. */
static const struct { const char *name; void **slot; } k_exports[] = {
    {"GetFileVersionInfoA",       (void **)&real.GetFileVersionInfoA},
    {"GetFileVersionInfoW",       (void **)&real.GetFileVersionInfoW},
    {"GetFileVersionInfoExA",     (void **)&real.GetFileVersionInfoExA},
    {"GetFileVersionInfoExW",     (void **)&real.GetFileVersionInfoExW},
    {"GetFileVersionInfoSizeA",   (void **)&real.GetFileVersionInfoSizeA},
    {"GetFileVersionInfoSizeW",   (void **)&real.GetFileVersionInfoSizeW},
    {"GetFileVersionInfoSizeExA", (void **)&real.GetFileVersionInfoSizeExA},
    {"GetFileVersionInfoSizeExW", (void **)&real.GetFileVersionInfoSizeExW},
    {"VerFindFileA",              (void **)&real.VerFindFileA},
    {"VerFindFileW",              (void **)&real.VerFindFileW},
    {"VerInstallFileA",           (void **)&real.VerInstallFileA},
    {"VerInstallFileW",           (void **)&real.VerInstallFileW},
    {"VerLanguageNameA",          (void **)&real.VerLanguageNameA},
    {"VerLanguageNameW",          (void **)&real.VerLanguageNameW},
    {"VerQueryValueA",            (void **)&real.VerQueryValueA},
    {"VerQueryValueW",            (void **)&real.VerQueryValueW},
};

/* wsmod_version_proxy_init: loads the real VERSION.dll from the Windows system folder by full path
 * (so it can never resolve back to this proxy) and looks up every export in the `real` table. */
bool wsmod_version_proxy_init(void)
{
    char path[MAX_PATH];
    UINT n = GetSystemDirectoryA(path, sizeof path);
    if (n == 0 || n + sizeof "\\version.dll" > sizeof path) return false;
    lstrcatA(path, "\\version.dll"); /* full path: never resolves to this proxy */

    HMODULE module = LoadLibraryA(path);
    if (!module) {
        wsmod_log("proxy: cannot load %s (error %lu)", path, GetLastError());
        return false;
    }
    for (size_t i = 0; i < sizeof k_exports / sizeof k_exports[0]; i++) {
        *k_exports[i].slot = (void *)GetProcAddress(module, k_exports[i].name);
        if (!*k_exports[i].slot) wsmod_log("proxy: real version.dll lacks %s", k_exports[i].name);
    }
    return true;
}

/* REQUIRE: shared first line of every wrapper below. If the real function was not found, fail the
 * call with a proper error code and return `failure`; otherwise fall through. */
#define REQUIRE(fn, failure) do { if (!real.fn) { SetLastError(ERROR_PROC_NOT_FOUND); return failure; } } while (0)

/* GetFileVersionInfoA: exported as "GetFileVersionInfoA"; passes the call to the real VERSION.dll unchanged
 * (fails cleanly with ERROR_PROC_NOT_FOUND if the real DLL lacks it). */
BOOL WINAPI proxy_GetFileVersionInfoA(LPCSTR a, DWORD b, DWORD c, LPVOID d)
{ REQUIRE(GetFileVersionInfoA, FALSE); return real.GetFileVersionInfoA(a, b, c, d); }

/* GetFileVersionInfoW: exported as "GetFileVersionInfoW"; passes the call to the real VERSION.dll unchanged
 * (fails cleanly with ERROR_PROC_NOT_FOUND if the real DLL lacks it). */
BOOL WINAPI proxy_GetFileVersionInfoW(LPCWSTR a, DWORD b, DWORD c, LPVOID d)
{ REQUIRE(GetFileVersionInfoW, FALSE); return real.GetFileVersionInfoW(a, b, c, d); }

/* GetFileVersionInfoExA: exported as "GetFileVersionInfoExA"; passes the call to the real VERSION.dll unchanged
 * (fails cleanly with ERROR_PROC_NOT_FOUND if the real DLL lacks it). */
BOOL WINAPI proxy_GetFileVersionInfoExA(DWORD a, LPCSTR b, DWORD c, DWORD d, LPVOID e)
{ REQUIRE(GetFileVersionInfoExA, FALSE); return real.GetFileVersionInfoExA(a, b, c, d, e); }

/* GetFileVersionInfoExW: exported as "GetFileVersionInfoExW"; passes the call to the real VERSION.dll unchanged
 * (fails cleanly with ERROR_PROC_NOT_FOUND if the real DLL lacks it). */
BOOL WINAPI proxy_GetFileVersionInfoExW(DWORD a, LPCWSTR b, DWORD c, DWORD d, LPVOID e)
{ REQUIRE(GetFileVersionInfoExW, FALSE); return real.GetFileVersionInfoExW(a, b, c, d, e); }

/* GetFileVersionInfoSizeA: exported as "GetFileVersionInfoSizeA"; passes the call to the real VERSION.dll unchanged
 * (fails cleanly with ERROR_PROC_NOT_FOUND if the real DLL lacks it). */
DWORD WINAPI proxy_GetFileVersionInfoSizeA(LPCSTR a, LPDWORD b)
{ REQUIRE(GetFileVersionInfoSizeA, 0); return real.GetFileVersionInfoSizeA(a, b); }

/* GetFileVersionInfoSizeW: exported as "GetFileVersionInfoSizeW"; passes the call to the real VERSION.dll unchanged
 * (fails cleanly with ERROR_PROC_NOT_FOUND if the real DLL lacks it). */
DWORD WINAPI proxy_GetFileVersionInfoSizeW(LPCWSTR a, LPDWORD b)
{ REQUIRE(GetFileVersionInfoSizeW, 0); return real.GetFileVersionInfoSizeW(a, b); }

/* GetFileVersionInfoSizeExA: exported as "GetFileVersionInfoSizeExA"; passes the call to the real VERSION.dll unchanged
 * (fails cleanly with ERROR_PROC_NOT_FOUND if the real DLL lacks it). */
DWORD WINAPI proxy_GetFileVersionInfoSizeExA(DWORD a, LPCSTR b, LPDWORD c)
{ REQUIRE(GetFileVersionInfoSizeExA, 0); return real.GetFileVersionInfoSizeExA(a, b, c); }

/* GetFileVersionInfoSizeExW: exported as "GetFileVersionInfoSizeExW"; passes the call to the real VERSION.dll unchanged
 * (fails cleanly with ERROR_PROC_NOT_FOUND if the real DLL lacks it). */
DWORD WINAPI proxy_GetFileVersionInfoSizeExW(DWORD a, LPCWSTR b, LPDWORD c)
{ REQUIRE(GetFileVersionInfoSizeExW, 0); return real.GetFileVersionInfoSizeExW(a, b, c); }

/* VerFindFileA: exported as "VerFindFileA"; passes the call to the real VERSION.dll unchanged
 * (fails cleanly with ERROR_PROC_NOT_FOUND if the real DLL lacks it). */
DWORD WINAPI proxy_VerFindFileA(DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPSTR e, PUINT f, LPSTR g, PUINT h)
{ REQUIRE(VerFindFileA, 0); return real.VerFindFileA(a, b, c, d, e, f, g, h); }

/* VerFindFileW: exported as "VerFindFileW"; passes the call to the real VERSION.dll unchanged
 * (fails cleanly with ERROR_PROC_NOT_FOUND if the real DLL lacks it). */
DWORD WINAPI proxy_VerFindFileW(DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPWSTR e, PUINT f, LPWSTR g, PUINT h)
{ REQUIRE(VerFindFileW, 0); return real.VerFindFileW(a, b, c, d, e, f, g, h); }

/* VerInstallFileA: exported as "VerInstallFileA"; passes the call to the real VERSION.dll unchanged
 * (fails cleanly with ERROR_PROC_NOT_FOUND if the real DLL lacks it). */
DWORD WINAPI proxy_VerInstallFileA(DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPCSTR e, LPCSTR f, LPSTR g, PUINT h)
{ REQUIRE(VerInstallFileA, 0); return real.VerInstallFileA(a, b, c, d, e, f, g, h); }

/* VerInstallFileW: exported as "VerInstallFileW"; passes the call to the real VERSION.dll unchanged
 * (fails cleanly with ERROR_PROC_NOT_FOUND if the real DLL lacks it). */
DWORD WINAPI proxy_VerInstallFileW(DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPCWSTR e, LPCWSTR f, LPWSTR g, PUINT h)
{ REQUIRE(VerInstallFileW, 0); return real.VerInstallFileW(a, b, c, d, e, f, g, h); }

/* VerLanguageNameA: exported as "VerLanguageNameA"; passes the call to the real VERSION.dll unchanged
 * (fails cleanly with ERROR_PROC_NOT_FOUND if the real DLL lacks it). */
DWORD WINAPI proxy_VerLanguageNameA(DWORD a, LPSTR b, DWORD c)
{ REQUIRE(VerLanguageNameA, 0); return real.VerLanguageNameA(a, b, c); }

/* VerLanguageNameW: exported as "VerLanguageNameW"; passes the call to the real VERSION.dll unchanged
 * (fails cleanly with ERROR_PROC_NOT_FOUND if the real DLL lacks it). */
DWORD WINAPI proxy_VerLanguageNameW(DWORD a, LPWSTR b, DWORD c)
{ REQUIRE(VerLanguageNameW, 0); return real.VerLanguageNameW(a, b, c); }

/* VerQueryValueA: exported as "VerQueryValueA"; passes the call to the real VERSION.dll unchanged
 * (fails cleanly with ERROR_PROC_NOT_FOUND if the real DLL lacks it). */
BOOL WINAPI proxy_VerQueryValueA(LPCVOID a, LPCSTR b, LPVOID *c, PUINT d)
{ REQUIRE(VerQueryValueA, FALSE); return real.VerQueryValueA(a, b, c, d); }

/* VerQueryValueW: exported as "VerQueryValueW"; passes the call to the real VERSION.dll unchanged
 * (fails cleanly with ERROR_PROC_NOT_FOUND if the real DLL lacks it). */
BOOL WINAPI proxy_VerQueryValueW(LPCVOID a, LPCWSTR b, LPVOID *c, PUINT d)
{ REQUIRE(VerQueryValueW, FALSE); return real.VerQueryValueW(a, b, c, d); }
