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

// Everything below is the proxy proper: one typed wrapper per VERSION.dll export. They are written out in full (no
// macro generates them) so each is easy to read and to compare with <winver.h>. version.def maps the exported name
// "X" to "proxy_X".

// The type of each export, with the same parameters as its wrapper below.
typedef BOOL WINAPI GetFileVersionInfoA_t(LPCSTR filename, DWORD handle, DWORD length, LPVOID data);
typedef BOOL WINAPI GetFileVersionInfoW_t(LPCWSTR filename, DWORD handle, DWORD length, LPVOID data);
typedef BOOL WINAPI GetFileVersionInfoExA_t(DWORD flags, LPCSTR filename, DWORD handle, DWORD length, LPVOID data);
typedef BOOL WINAPI GetFileVersionInfoExW_t(DWORD flags, LPCWSTR filename, DWORD handle, DWORD length, LPVOID data);
typedef DWORD WINAPI GetFileVersionInfoSizeA_t(LPCSTR filename, LPDWORD handle);
typedef DWORD WINAPI GetFileVersionInfoSizeW_t(LPCWSTR filename, LPDWORD handle);
typedef DWORD WINAPI GetFileVersionInfoSizeExA_t(DWORD flags, LPCSTR filename, LPDWORD handle);
typedef DWORD WINAPI GetFileVersionInfoSizeExW_t(DWORD flags, LPCWSTR filename, LPDWORD handle);
typedef DWORD WINAPI VerFindFileA_t(DWORD flags, LPCSTR file_name, LPCSTR windows_dir, LPCSTR app_dir,
                                    LPSTR current_dir, PUINT current_dir_length, LPSTR destination_dir,
                                    PUINT destination_dir_length);
typedef DWORD WINAPI VerFindFileW_t(DWORD flags, LPCWSTR file_name, LPCWSTR windows_dir, LPCWSTR app_dir,
                                    LPWSTR current_dir, PUINT current_dir_length, LPWSTR destination_dir,
                                    PUINT destination_dir_length);
typedef DWORD WINAPI VerInstallFileA_t(DWORD flags, LPCSTR source_file_name, LPCSTR destination_file_name,
                                       LPCSTR source_dir, LPCSTR destination_dir, LPCSTR current_dir, LPSTR temp_file,
                                       PUINT temp_file_length);
typedef DWORD WINAPI VerInstallFileW_t(DWORD flags, LPCWSTR source_file_name, LPCWSTR destination_file_name,
                                       LPCWSTR source_dir, LPCWSTR destination_dir, LPCWSTR current_dir,
                                       LPWSTR temp_file, PUINT temp_file_length);
typedef DWORD WINAPI VerLanguageNameA_t(DWORD language_id, LPSTR buffer, DWORD buffer_length);
typedef DWORD WINAPI VerLanguageNameW_t(DWORD language_id, LPWSTR buffer, DWORD buffer_length);
typedef BOOL WINAPI VerQueryValueA_t(LPCVOID block, LPCSTR sub_block, LPVOID* buffer, PUINT length);
typedef BOOL WINAPI VerQueryValueW_t(LPCVOID block, LPCWSTR sub_block, LPVOID* buffer, PUINT length);

// Each type must match the function's declaration in <winver.h> and the wrapper exported in its place (declared in
// version_exports.h), so a wrong parameter is a build error rather than a corrupted call. _Generic only compares
// types: it does not call the functions or make this DLL import the real ones.
// VerFindFile and VerInstallFile are checked against their wrappers only: MinGW's <winver.h> declares their input
// strings LPSTR, where Microsoft's SDK and documentation have LPCSTR (as here). The calls are the same either way.
static_assert(_Generic(&GetFileVersionInfoA, GetFileVersionInfoA_t*: true, default: false),
              "GetFileVersionInfoA_t differs from <winver.h>");
static_assert(_Generic(&proxy_GetFileVersionInfoA, GetFileVersionInfoA_t*: true, default: false),
              "proxy_GetFileVersionInfoA differs from GetFileVersionInfoA_t");
static_assert(_Generic(&GetFileVersionInfoW, GetFileVersionInfoW_t*: true, default: false),
              "GetFileVersionInfoW_t differs from <winver.h>");
static_assert(_Generic(&proxy_GetFileVersionInfoW, GetFileVersionInfoW_t*: true, default: false),
              "proxy_GetFileVersionInfoW differs from GetFileVersionInfoW_t");
static_assert(_Generic(&GetFileVersionInfoExA, GetFileVersionInfoExA_t*: true, default: false),
              "GetFileVersionInfoExA_t differs from <winver.h>");
static_assert(_Generic(&proxy_GetFileVersionInfoExA, GetFileVersionInfoExA_t*: true, default: false),
              "proxy_GetFileVersionInfoExA differs from GetFileVersionInfoExA_t");
static_assert(_Generic(&GetFileVersionInfoExW, GetFileVersionInfoExW_t*: true, default: false),
              "GetFileVersionInfoExW_t differs from <winver.h>");
static_assert(_Generic(&proxy_GetFileVersionInfoExW, GetFileVersionInfoExW_t*: true, default: false),
              "proxy_GetFileVersionInfoExW differs from GetFileVersionInfoExW_t");
static_assert(_Generic(&GetFileVersionInfoSizeA, GetFileVersionInfoSizeA_t*: true, default: false),
              "GetFileVersionInfoSizeA_t differs from <winver.h>");
static_assert(_Generic(&proxy_GetFileVersionInfoSizeA, GetFileVersionInfoSizeA_t*: true, default: false),
              "proxy_GetFileVersionInfoSizeA differs from GetFileVersionInfoSizeA_t");
static_assert(_Generic(&GetFileVersionInfoSizeW, GetFileVersionInfoSizeW_t*: true, default: false),
              "GetFileVersionInfoSizeW_t differs from <winver.h>");
static_assert(_Generic(&proxy_GetFileVersionInfoSizeW, GetFileVersionInfoSizeW_t*: true, default: false),
              "proxy_GetFileVersionInfoSizeW differs from GetFileVersionInfoSizeW_t");
static_assert(_Generic(&GetFileVersionInfoSizeExA, GetFileVersionInfoSizeExA_t*: true, default: false),
              "GetFileVersionInfoSizeExA_t differs from <winver.h>");
static_assert(_Generic(&proxy_GetFileVersionInfoSizeExA, GetFileVersionInfoSizeExA_t*: true, default: false),
              "proxy_GetFileVersionInfoSizeExA differs from GetFileVersionInfoSizeExA_t");
static_assert(_Generic(&GetFileVersionInfoSizeExW, GetFileVersionInfoSizeExW_t*: true, default: false),
              "GetFileVersionInfoSizeExW_t differs from <winver.h>");
static_assert(_Generic(&proxy_GetFileVersionInfoSizeExW, GetFileVersionInfoSizeExW_t*: true, default: false),
              "proxy_GetFileVersionInfoSizeExW differs from GetFileVersionInfoSizeExW_t");
static_assert(_Generic(&proxy_VerFindFileA, VerFindFileA_t*: true, default: false),
              "proxy_VerFindFileA differs from VerFindFileA_t");
static_assert(_Generic(&proxy_VerFindFileW, VerFindFileW_t*: true, default: false),
              "proxy_VerFindFileW differs from VerFindFileW_t");
static_assert(_Generic(&proxy_VerInstallFileA, VerInstallFileA_t*: true, default: false),
              "proxy_VerInstallFileA differs from VerInstallFileA_t");
static_assert(_Generic(&proxy_VerInstallFileW, VerInstallFileW_t*: true, default: false),
              "proxy_VerInstallFileW differs from VerInstallFileW_t");
static_assert(_Generic(&VerLanguageNameA, VerLanguageNameA_t*: true, default: false),
              "VerLanguageNameA_t differs from <winver.h>");
static_assert(_Generic(&proxy_VerLanguageNameA, VerLanguageNameA_t*: true, default: false),
              "proxy_VerLanguageNameA differs from VerLanguageNameA_t");
static_assert(_Generic(&VerLanguageNameW, VerLanguageNameW_t*: true, default: false),
              "VerLanguageNameW_t differs from <winver.h>");
static_assert(_Generic(&proxy_VerLanguageNameW, VerLanguageNameW_t*: true, default: false),
              "proxy_VerLanguageNameW differs from VerLanguageNameW_t");
static_assert(_Generic(&VerQueryValueA, VerQueryValueA_t*: true, default: false),
              "VerQueryValueA_t differs from <winver.h>");
static_assert(_Generic(&proxy_VerQueryValueA, VerQueryValueA_t*: true, default: false),
              "proxy_VerQueryValueA differs from VerQueryValueA_t");
static_assert(_Generic(&VerQueryValueW, VerQueryValueW_t*: true, default: false),
              "VerQueryValueW_t differs from <winver.h>");
static_assert(_Generic(&proxy_VerQueryValueW, VerQueryValueW_t*: true, default: false),
              "proxy_VerQueryValueW differs from VerQueryValueW_t");

static struct {
    GetFileVersionInfoA_t* GetFileVersionInfoA;
    GetFileVersionInfoW_t* GetFileVersionInfoW;
    GetFileVersionInfoExA_t* GetFileVersionInfoExA;
    GetFileVersionInfoExW_t* GetFileVersionInfoExW;
    GetFileVersionInfoSizeA_t* GetFileVersionInfoSizeA;
    GetFileVersionInfoSizeW_t* GetFileVersionInfoSizeW;
    GetFileVersionInfoSizeExA_t* GetFileVersionInfoSizeExA;
    GetFileVersionInfoSizeExW_t* GetFileVersionInfoSizeExW;
    VerFindFileA_t* VerFindFileA;
    VerFindFileW_t* VerFindFileW;
    VerInstallFileA_t* VerInstallFileA;
    VerInstallFileW_t* VerInstallFileW;
    VerLanguageNameA_t* VerLanguageNameA;
    VerLanguageNameW_t* VerLanguageNameW;
    VerQueryValueA_t* VerQueryValueA;
    VerQueryValueW_t* VerQueryValueW;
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
    const UINT length = GetSystemDirectoryA(path, sizeof path);
    if (length == 0 || length + sizeof "\\version.dll" > sizeof path) {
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

/// Shared first line of the wrappers below (all but VerFindFile's, which also empty their buffers). If the real
/// function was not found, fails the call with a proper error code and returns `failure`; otherwise falls through.
#define REQUIRE(fn, failure) do { if (!real.fn) { SetLastError(ERROR_PROC_NOT_FOUND); return failure; } } while (0)

/// Forwards GetFileVersionInfoA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
BOOL WINAPI proxy_GetFileVersionInfoA(const LPCSTR filename, const DWORD handle, const DWORD length, LPVOID data) {
    REQUIRE(GetFileVersionInfoA, FALSE);
    return real.GetFileVersionInfoA(filename, handle, length, data);
}

/// Forwards GetFileVersionInfoW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
BOOL WINAPI proxy_GetFileVersionInfoW(const LPCWSTR filename, const DWORD handle, const DWORD length, LPVOID data) {
    REQUIRE(GetFileVersionInfoW, FALSE);
    return real.GetFileVersionInfoW(filename, handle, length, data);
}

/// Forwards GetFileVersionInfoExA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
BOOL WINAPI proxy_GetFileVersionInfoExA(const DWORD flags, const LPCSTR filename, const DWORD handle,
                                        const DWORD length, LPVOID data) {
    REQUIRE(GetFileVersionInfoExA, FALSE);
    return real.GetFileVersionInfoExA(flags, filename, handle, length, data);
}

/// Forwards GetFileVersionInfoExW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
BOOL WINAPI proxy_GetFileVersionInfoExW(const DWORD flags, const LPCWSTR filename, const DWORD handle,
                                        const DWORD length, LPVOID data) {
    REQUIRE(GetFileVersionInfoExW, FALSE);
    return real.GetFileVersionInfoExW(flags, filename, handle, length, data);
}

/// Forwards GetFileVersionInfoSizeA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_GetFileVersionInfoSizeA(const LPCSTR filename, LPDWORD handle) {
    REQUIRE(GetFileVersionInfoSizeA, 0);
    return real.GetFileVersionInfoSizeA(filename, handle);
}

/// Forwards GetFileVersionInfoSizeW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_GetFileVersionInfoSizeW(const LPCWSTR filename, LPDWORD handle) {
    REQUIRE(GetFileVersionInfoSizeW, 0);
    return real.GetFileVersionInfoSizeW(filename, handle);
}

/// Forwards GetFileVersionInfoSizeExA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real
/// DLL lacks it.
DWORD WINAPI proxy_GetFileVersionInfoSizeExA(const DWORD flags, const LPCSTR filename, LPDWORD handle) {
    REQUIRE(GetFileVersionInfoSizeExA, 0);
    return real.GetFileVersionInfoSizeExA(flags, filename, handle);
}

/// Forwards GetFileVersionInfoSizeExW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real
/// DLL lacks it.
DWORD WINAPI proxy_GetFileVersionInfoSizeExW(const DWORD flags, const LPCWSTR filename, LPDWORD handle) {
    REQUIRE(GetFileVersionInfoSizeExW, 0);
    return real.GetFileVersionInfoSizeExW(flags, filename, handle);
}

/// Gives back an empty string in a directory buffer that VerFindFile would have filled, when the real function is
/// missing: so a caller finds nothing there rather than whatever the buffer held.
///
/// @param buffer  The buffer, or nullptr.
/// @param length  Its length in characters on the way in; set to 1 (the terminator) when the buffer takes it.
static void empty_directory_a(LPSTR buffer, PUINT length) {
    if (buffer && length && *length >= 1) {
        buffer[0] = '\0';
        *length = 1;
    }
}

/// The wide-character version of empty_directory_a.
///
/// @param buffer  The buffer, or nullptr.
/// @param length  Its length in characters on the way in; set to 1 (the terminator) when the buffer takes it.
static void empty_directory_w(LPWSTR buffer, PUINT length) {
    if (buffer && length && *length >= 1) {
        buffer[0] = L'\0';
        *length = 1;
    }
}

/// Forwards VerFindFileA to the real VERSION.dll unchanged. Its VFF_* bits have no failure value, so if the real
/// DLL lacks it, it returns 0 with both directories empty and the last error ERROR_PROC_NOT_FOUND.
DWORD WINAPI proxy_VerFindFileA(const DWORD flags, const LPCSTR file_name, const LPCSTR windows_dir,
                                const LPCSTR app_dir, LPSTR current_dir,
                                PUINT current_dir_length, LPSTR destination_dir, PUINT destination_dir_length) {
    if (!real.VerFindFileA) {
        empty_directory_a(current_dir, current_dir_length);
        empty_directory_a(destination_dir, destination_dir_length);
        SetLastError(ERROR_PROC_NOT_FOUND);
        return 0;
    }
    return real.VerFindFileA(flags, file_name, windows_dir, app_dir, current_dir, current_dir_length, destination_dir,
                             destination_dir_length);
}

/// Forwards VerFindFileW to the real VERSION.dll unchanged. Its VFF_* bits have no failure value, so if the real
/// DLL lacks it, it returns 0 with both directories empty and the last error ERROR_PROC_NOT_FOUND.
DWORD WINAPI proxy_VerFindFileW(const DWORD flags, const LPCWSTR file_name, const LPCWSTR windows_dir,
                                const LPCWSTR app_dir,
                                LPWSTR current_dir, PUINT current_dir_length, LPWSTR destination_dir,
                                PUINT destination_dir_length) {
    if (!real.VerFindFileW) {
        empty_directory_w(current_dir, current_dir_length);
        empty_directory_w(destination_dir, destination_dir_length);
        SetLastError(ERROR_PROC_NOT_FOUND);
        return 0;
    }
    return real.VerFindFileW(flags, file_name, windows_dir, app_dir, current_dir, current_dir_length, destination_dir,
                             destination_dir_length);
}

/// Forwards VerInstallFileA to the real VERSION.dll unchanged. If the real DLL lacks it, it returns
/// VIF_CANNOTREADSRC with the last error ERROR_PROC_NOT_FOUND: 0 would mean the file was installed.
DWORD WINAPI proxy_VerInstallFileA(const DWORD flags, const LPCSTR source_file_name, const LPCSTR destination_file_name,
                                   const LPCSTR source_dir, const LPCSTR destination_dir, const LPCSTR current_dir,
                                   LPSTR temp_file,
                                   PUINT temp_file_length) {
    REQUIRE(VerInstallFileA, VIF_CANNOTREADSRC);
    return real.VerInstallFileA(flags, source_file_name, destination_file_name, source_dir, destination_dir,
                                current_dir, temp_file, temp_file_length);
}

/// Forwards VerInstallFileW to the real VERSION.dll unchanged. If the real DLL lacks it, it returns
/// VIF_CANNOTREADSRC with the last error ERROR_PROC_NOT_FOUND: 0 would mean the file was installed.
DWORD WINAPI proxy_VerInstallFileW(const DWORD flags, const LPCWSTR source_file_name,
                                   const LPCWSTR destination_file_name,
                                   const LPCWSTR source_dir, const LPCWSTR destination_dir, const LPCWSTR current_dir,
                                   LPWSTR temp_file,
                                   PUINT temp_file_length) {
    REQUIRE(VerInstallFileW, VIF_CANNOTREADSRC);
    return real.VerInstallFileW(flags, source_file_name, destination_file_name, source_dir, destination_dir,
                                current_dir, temp_file, temp_file_length);
}

/// Forwards VerLanguageNameA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_VerLanguageNameA(const DWORD language_id, LPSTR buffer, const DWORD buffer_length) {
    REQUIRE(VerLanguageNameA, 0);
    return real.VerLanguageNameA(language_id, buffer, buffer_length);
}

/// Forwards VerLanguageNameW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_VerLanguageNameW(const DWORD language_id, LPWSTR buffer, const DWORD buffer_length) {
    REQUIRE(VerLanguageNameW, 0);
    return real.VerLanguageNameW(language_id, buffer, buffer_length);
}

/// Forwards VerQueryValueA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
BOOL WINAPI proxy_VerQueryValueA(const LPCVOID block, const LPCSTR sub_block, LPVOID* buffer, PUINT length) {
    REQUIRE(VerQueryValueA, FALSE);
    return real.VerQueryValueA(block, sub_block, buffer, length);
}

/// Forwards VerQueryValueW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
BOOL WINAPI proxy_VerQueryValueW(const LPCVOID block, const LPCWSTR sub_block, LPVOID* buffer, PUINT length) {
    REQUIRE(VerQueryValueW, FALSE);
    return real.VerQueryValueW(block, sub_block, buffer, length);
}
