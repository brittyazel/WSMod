// version_proxy.c - the VERSION.dll forwarding layer
//
// Loads the real system VERSION.dll by full path and exports one typed wrapper per function, each
// passing the call straight through, so the game cannot tell the proxy is there.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "version_proxy.h"

#include "version_exports.h"

#include "../platform/log.h"

#include <windows.h>

// Everything below is the proxy proper: one typed wrapper per VERSION.dll export. They are written out in full (no macros)
// so each is easy to read and to compare with <winver.h>. version.def maps the
// exported name "X" to "proxy_X".

typedef BOOL (WINAPI *GetFileVersionInfoA_t)(LPCSTR, DWORD, DWORD, LPVOID);
typedef BOOL (WINAPI *GetFileVersionInfoW_t)(LPCWSTR, DWORD, DWORD, LPVOID);
typedef BOOL (WINAPI *GetFileVersionInfoExA_t)(DWORD, LPCSTR, DWORD, DWORD, LPVOID);
typedef BOOL (WINAPI *GetFileVersionInfoExW_t)(DWORD, LPCWSTR, DWORD, DWORD, LPVOID);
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
typedef BOOL (WINAPI *VerQueryValueA_t)(LPCVOID, LPCSTR, LPVOID*, PUINT);
typedef BOOL (WINAPI *VerQueryValueW_t)(LPCVOID, LPCWSTR, LPVOID*, PUINT);

static struct {
    GetFileVersionInfoA_t GetFileVersionInfoA;
    GetFileVersionInfoW_t GetFileVersionInfoW;
    GetFileVersionInfoExA_t GetFileVersionInfoExA;
    GetFileVersionInfoExW_t GetFileVersionInfoExW;
    GetFileVersionInfoSizeA_t GetFileVersionInfoSizeA;
    GetFileVersionInfoSizeW_t GetFileVersionInfoSizeW;
    GetFileVersionInfoSizeExA_t GetFileVersionInfoSizeExA;
    GetFileVersionInfoSizeExW_t GetFileVersionInfoSizeExW;
    VerFindFileA_t VerFindFileA;
    VerFindFileW_t VerFindFileW;
    VerInstallFileA_t VerInstallFileA;
    VerInstallFileW_t VerInstallFileW;
    VerLanguageNameA_t VerLanguageNameA;
    VerLanguageNameW_t VerLanguageNameW;
    VerQueryValueA_t VerQueryValueA;
    VerQueryValueW_t VerQueryValueW;
} real;

// Export name -> slot in `real`, used once to resolve everything.
static const struct {
    const char* name;
    void** slot;
} k_exports[] = {
        {.name = "GetFileVersionInfoA", .slot = (void**)&real.GetFileVersionInfoA},
        {.name = "GetFileVersionInfoW", .slot = (void**)&real.GetFileVersionInfoW},
        {.name = "GetFileVersionInfoExA", .slot = (void**)&real.GetFileVersionInfoExA},
        {.name = "GetFileVersionInfoExW", .slot = (void**)&real.GetFileVersionInfoExW},
        {.name = "GetFileVersionInfoSizeA", .slot = (void**)&real.GetFileVersionInfoSizeA},
        {.name = "GetFileVersionInfoSizeW", .slot = (void**)&real.GetFileVersionInfoSizeW},
        {.name = "GetFileVersionInfoSizeExA", .slot = (void**)&real.GetFileVersionInfoSizeExA},
        {.name = "GetFileVersionInfoSizeExW", .slot = (void**)&real.GetFileVersionInfoSizeExW},
        {.name = "VerFindFileA", .slot = (void**)&real.VerFindFileA},
        {.name = "VerFindFileW", .slot = (void**)&real.VerFindFileW},
        {.name = "VerInstallFileA", .slot = (void**)&real.VerInstallFileA},
        {.name = "VerInstallFileW", .slot = (void**)&real.VerInstallFileW},
        {.name = "VerLanguageNameA", .slot = (void**)&real.VerLanguageNameA},
        {.name = "VerLanguageNameW", .slot = (void**)&real.VerLanguageNameW},
        {.name = "VerQueryValueA", .slot = (void**)&real.VerQueryValueA},
        {.name = "VerQueryValueW", .slot = (void**)&real.VerQueryValueW},
    };

/// Loads the real VERSION.dll from the Windows system folder by full path, so it can never resolve back to
/// this proxy, then looks up every export in the `real` table.
bool wsmod_version_proxy_init() {
    char path[MAX_PATH];
    const UINT n = GetSystemDirectoryA(path, sizeof path);
    if (n == 0 || n + sizeof "\\version.dll" > sizeof path) {
        return false;
    }
    lstrcatA(path, "\\version.dll"); // full path: never resolves to this proxy

    HMODULE module = LoadLibraryA(path);
    if (!module) {
        wsmod_log("proxy: cannot load %s (error %lu)", path, GetLastError());
        return false;
    }
    for (size_t i = 0; i < sizeof k_exports / sizeof k_exports[0]; i++) {
        *k_exports[i].slot = (void*)GetProcAddress(module, k_exports[i].name);
        if (!*k_exports[i].slot) {
            wsmod_log("proxy: real version.dll lacks %s", k_exports[i].name);
        }
    }
    return true;
}

/// Shared first line of every wrapper below. If the real function was not found, fails the call with a
/// proper error code and returns `failure`; otherwise falls through.
#define REQUIRE(fn, failure) do { if (!real.fn) { SetLastError(ERROR_PROC_NOT_FOUND); return failure; } } while (0)

/// Forwards GetFileVersionInfoA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
BOOL WINAPI proxy_GetFileVersionInfoA(LPCSTR filename, DWORD handle, DWORD length, LPVOID data) {
    REQUIRE(GetFileVersionInfoA, FALSE);
    return real.GetFileVersionInfoA(filename, handle, length, data);
}

/// Forwards GetFileVersionInfoW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
BOOL WINAPI proxy_GetFileVersionInfoW(LPCWSTR filename, DWORD handle, DWORD length, LPVOID data) {
    REQUIRE(GetFileVersionInfoW, FALSE);
    return real.GetFileVersionInfoW(filename, handle, length, data);
}

/// Forwards GetFileVersionInfoExA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
BOOL WINAPI proxy_GetFileVersionInfoExA(DWORD flags, LPCSTR filename, DWORD handle, DWORD length, LPVOID data) {
    REQUIRE(GetFileVersionInfoExA, FALSE);
    return real.GetFileVersionInfoExA(flags, filename, handle, length, data);
}

/// Forwards GetFileVersionInfoExW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
BOOL WINAPI proxy_GetFileVersionInfoExW(DWORD flags, LPCWSTR filename, DWORD handle, DWORD length, LPVOID data) {
    REQUIRE(GetFileVersionInfoExW, FALSE);
    return real.GetFileVersionInfoExW(flags, filename, handle, length, data);
}

/// Forwards GetFileVersionInfoSizeA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_GetFileVersionInfoSizeA(LPCSTR filename, LPDWORD handle) {
    REQUIRE(GetFileVersionInfoSizeA, 0);
    return real.GetFileVersionInfoSizeA(filename, handle);
}

/// Forwards GetFileVersionInfoSizeW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_GetFileVersionInfoSizeW(LPCWSTR filename, LPDWORD handle) {
    REQUIRE(GetFileVersionInfoSizeW, 0);
    return real.GetFileVersionInfoSizeW(filename, handle);
}

/// Forwards GetFileVersionInfoSizeExA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_GetFileVersionInfoSizeExA(DWORD flags, LPCSTR filename, LPDWORD handle) {
    REQUIRE(GetFileVersionInfoSizeExA, 0);
    return real.GetFileVersionInfoSizeExA(flags, filename, handle);
}

/// Forwards GetFileVersionInfoSizeExW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_GetFileVersionInfoSizeExW(DWORD flags, LPCWSTR filename, LPDWORD handle) {
    REQUIRE(GetFileVersionInfoSizeExW, 0);
    return real.GetFileVersionInfoSizeExW(flags, filename, handle);
}

/// Forwards VerFindFileA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_VerFindFileA(DWORD flags, LPCSTR file_name, LPCSTR windows_dir, LPCSTR app_dir, LPSTR current_dir,
                                PUINT current_dir_length, LPSTR destination_dir, PUINT destination_dir_length) {
    REQUIRE(VerFindFileA, 0);
    return real.VerFindFileA(flags, file_name, windows_dir, app_dir, current_dir, current_dir_length, destination_dir,
                             destination_dir_length);
}

/// Forwards VerFindFileW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_VerFindFileW(DWORD flags, LPCWSTR file_name, LPCWSTR windows_dir, LPCWSTR app_dir,
                                LPWSTR current_dir, PUINT current_dir_length, LPWSTR destination_dir,
                                PUINT destination_dir_length) {
    REQUIRE(VerFindFileW, 0);
    return real.VerFindFileW(flags, file_name, windows_dir, app_dir, current_dir, current_dir_length, destination_dir,
                             destination_dir_length);
}

/// Forwards VerInstallFileA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_VerInstallFileA(DWORD flags, LPCSTR source_file_name, LPCSTR destination_file_name,
                                   LPCSTR source_dir, LPCSTR destination_dir, LPCSTR current_dir, LPSTR temp_file,
                                   PUINT temp_file_length) {
    REQUIRE(VerInstallFileA, 0);
    return real.VerInstallFileA(flags, source_file_name, destination_file_name, source_dir, destination_dir,
                                current_dir, temp_file, temp_file_length);
}

/// Forwards VerInstallFileW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_VerInstallFileW(DWORD flags, LPCWSTR source_file_name, LPCWSTR destination_file_name,
                                   LPCWSTR source_dir, LPCWSTR destination_dir, LPCWSTR current_dir, LPWSTR temp_file,
                                   PUINT temp_file_length) {
    REQUIRE(VerInstallFileW, 0);
    return real.VerInstallFileW(flags, source_file_name, destination_file_name, source_dir, destination_dir,
                                current_dir, temp_file, temp_file_length);
}

/// Forwards VerLanguageNameA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_VerLanguageNameA(DWORD language_id, LPSTR buffer, DWORD buffer_length) {
    REQUIRE(VerLanguageNameA, 0);
    return real.VerLanguageNameA(language_id, buffer, buffer_length);
}

/// Forwards VerLanguageNameW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_VerLanguageNameW(DWORD language_id, LPWSTR buffer, DWORD buffer_length) {
    REQUIRE(VerLanguageNameW, 0);
    return real.VerLanguageNameW(language_id, buffer, buffer_length);
}

/// Forwards VerQueryValueA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
BOOL WINAPI proxy_VerQueryValueA(LPCVOID block, LPCSTR sub_block, LPVOID* buffer, PUINT length) {
    REQUIRE(VerQueryValueA, FALSE);
    return real.VerQueryValueA(block, sub_block, buffer, length);
}

/// Forwards VerQueryValueW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
BOOL WINAPI proxy_VerQueryValueW(LPCVOID block, LPCWSTR sub_block, LPVOID* buffer, PUINT length) {
    REQUIRE(VerQueryValueW, FALSE);
    return real.VerQueryValueW(block, sub_block, buffer, length);
}
