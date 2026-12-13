// version_exports - the functions VERSION.dll exports, as this proxy provides them
//
// version.def maps each real export name (e.g. GetFileVersionInfoA) to the matching proxy_<name>
// function below. Nothing calls them by name: the Windows loader reaches them through the export
// table. Declaring them here makes that deliberate, so -Wmissing-prototypes can still flag any
// other function that is accidentally public.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_VERSION_EXPORTS_H
#define WSMOD_VERSION_EXPORTS_H

#include <windows.h>

/// Forwards GetFileVersionInfoA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
BOOL WINAPI proxy_GetFileVersionInfoA(LPCSTR a, DWORD b, DWORD c, LPVOID d);
/// Forwards GetFileVersionInfoW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
BOOL WINAPI proxy_GetFileVersionInfoW(LPCWSTR a, DWORD b, DWORD c, LPVOID d);
/// Forwards GetFileVersionInfoExA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
BOOL WINAPI proxy_GetFileVersionInfoExA(DWORD a, LPCSTR b, DWORD c, DWORD d, LPVOID e);
/// Forwards GetFileVersionInfoExW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
BOOL WINAPI proxy_GetFileVersionInfoExW(DWORD a, LPCWSTR b, DWORD c, DWORD d, LPVOID e);
/// Forwards GetFileVersionInfoSizeA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_GetFileVersionInfoSizeA(LPCSTR a, LPDWORD b);
/// Forwards GetFileVersionInfoSizeW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_GetFileVersionInfoSizeW(LPCWSTR a, LPDWORD b);
/// Forwards GetFileVersionInfoSizeExA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_GetFileVersionInfoSizeExA(DWORD a, LPCSTR b, LPDWORD c);
/// Forwards GetFileVersionInfoSizeExW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_GetFileVersionInfoSizeExW(DWORD a, LPCWSTR b, LPDWORD c);
/// Forwards VerFindFileA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_VerFindFileA(DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPSTR e, PUINT f, LPSTR g, PUINT h);
/// Forwards VerFindFileW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_VerFindFileW(DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPWSTR e, PUINT f, LPWSTR g, PUINT h);
/// Forwards VerInstallFileA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_VerInstallFileA(DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPCSTR e, LPCSTR f, LPSTR g, PUINT h);
/// Forwards VerInstallFileW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_VerInstallFileW(DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPCWSTR e, LPCWSTR f, LPWSTR g, PUINT h);
/// Forwards VerLanguageNameA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_VerLanguageNameA(DWORD a, LPSTR b, DWORD c);
/// Forwards VerLanguageNameW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
DWORD WINAPI proxy_VerLanguageNameW(DWORD a, LPWSTR b, DWORD c);
/// Forwards VerQueryValueA to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
BOOL WINAPI proxy_VerQueryValueA(LPCVOID a, LPCSTR b, LPVOID* c, PUINT d);
/// Forwards VerQueryValueW to the real VERSION.dll unchanged; fails with ERROR_PROC_NOT_FOUND if the real DLL
/// lacks it.
BOOL WINAPI proxy_VerQueryValueW(LPCVOID a, LPCWSTR b, LPVOID* c, PUINT d);

#endif
