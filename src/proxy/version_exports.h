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

BOOL WINAPI proxy_GetFileVersionInfoA(LPCSTR a, DWORD b, DWORD c, LPVOID d);
BOOL WINAPI proxy_GetFileVersionInfoW(LPCWSTR a, DWORD b, DWORD c, LPVOID d);
BOOL WINAPI proxy_GetFileVersionInfoExA(DWORD a, LPCSTR b, DWORD c, DWORD d, LPVOID e);
BOOL WINAPI proxy_GetFileVersionInfoExW(DWORD a, LPCWSTR b, DWORD c, DWORD d, LPVOID e);
DWORD WINAPI proxy_GetFileVersionInfoSizeA(LPCSTR a, LPDWORD b);
DWORD WINAPI proxy_GetFileVersionInfoSizeW(LPCWSTR a, LPDWORD b);
DWORD WINAPI proxy_GetFileVersionInfoSizeExA(DWORD a, LPCSTR b, LPDWORD c);
DWORD WINAPI proxy_GetFileVersionInfoSizeExW(DWORD a, LPCWSTR b, LPDWORD c);
DWORD WINAPI proxy_VerFindFileA(DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPSTR e, PUINT f, LPSTR g, PUINT h);
DWORD WINAPI proxy_VerFindFileW(DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPWSTR e, PUINT f, LPWSTR g, PUINT h);
DWORD WINAPI proxy_VerInstallFileA(DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPCSTR e, LPCSTR f, LPSTR g, PUINT h);
DWORD WINAPI proxy_VerInstallFileW(DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPCWSTR e, LPCWSTR f, LPWSTR g, PUINT h);
DWORD WINAPI proxy_VerLanguageNameA(DWORD a, LPSTR b, DWORD c);
DWORD WINAPI proxy_VerLanguageNameW(DWORD a, LPWSTR b, DWORD c);
BOOL WINAPI proxy_VerQueryValueA(LPCVOID a, LPCSTR b, LPVOID* c, PUINT d);
BOOL WINAPI proxy_VerQueryValueW(LPCVOID a, LPCWSTR b, LPVOID* c, PUINT d);

#endif
