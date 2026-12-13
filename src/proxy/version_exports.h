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

/// Not called by name: Windows routes the game's call to GetFileVersionInfoA here, through the export table in
/// version.def.
BOOL WINAPI proxy_GetFileVersionInfoA(LPCSTR a, DWORD b, DWORD c, LPVOID d);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoW here, through the export table in
/// version.def.
BOOL WINAPI proxy_GetFileVersionInfoW(LPCWSTR a, DWORD b, DWORD c, LPVOID d);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoExA here, through the export table in
/// version.def.
BOOL WINAPI proxy_GetFileVersionInfoExA(DWORD a, LPCSTR b, DWORD c, DWORD d, LPVOID e);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoExW here, through the export table in
/// version.def.
BOOL WINAPI proxy_GetFileVersionInfoExW(DWORD a, LPCWSTR b, DWORD c, DWORD d, LPVOID e);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoSizeA here, through the export table in
/// version.def.
DWORD WINAPI proxy_GetFileVersionInfoSizeA(LPCSTR a, LPDWORD b);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoSizeW here, through the export table in
/// version.def.
DWORD WINAPI proxy_GetFileVersionInfoSizeW(LPCWSTR a, LPDWORD b);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoSizeExA here, through the export table in
/// version.def.
DWORD WINAPI proxy_GetFileVersionInfoSizeExA(DWORD a, LPCSTR b, LPDWORD c);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoSizeExW here, through the export table in
/// version.def.
DWORD WINAPI proxy_GetFileVersionInfoSizeExW(DWORD a, LPCWSTR b, LPDWORD c);
/// Not called by name: Windows routes the game's call to VerFindFileA here, through the export table in
/// version.def.
DWORD WINAPI proxy_VerFindFileA(DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPSTR e, PUINT f, LPSTR g, PUINT h);
/// Not called by name: Windows routes the game's call to VerFindFileW here, through the export table in
/// version.def.
DWORD WINAPI proxy_VerFindFileW(DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPWSTR e, PUINT f, LPWSTR g, PUINT h);
/// Not called by name: Windows routes the game's call to VerInstallFileA here, through the export table in
/// version.def.
DWORD WINAPI proxy_VerInstallFileA(DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPCSTR e, LPCSTR f, LPSTR g, PUINT h);
/// Not called by name: Windows routes the game's call to VerInstallFileW here, through the export table in
/// version.def.
DWORD WINAPI proxy_VerInstallFileW(DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPCWSTR e, LPCWSTR f, LPWSTR g, PUINT h);
/// Not called by name: Windows routes the game's call to VerLanguageNameA here, through the export table in
/// version.def.
DWORD WINAPI proxy_VerLanguageNameA(DWORD a, LPSTR b, DWORD c);
/// Not called by name: Windows routes the game's call to VerLanguageNameW here, through the export table in
/// version.def.
DWORD WINAPI proxy_VerLanguageNameW(DWORD a, LPWSTR b, DWORD c);
/// Not called by name: Windows routes the game's call to VerQueryValueA here, through the export table in
/// version.def.
BOOL WINAPI proxy_VerQueryValueA(LPCVOID a, LPCSTR b, LPVOID* c, PUINT d);
/// Not called by name: Windows routes the game's call to VerQueryValueW here, through the export table in
/// version.def.
BOOL WINAPI proxy_VerQueryValueW(LPCVOID a, LPCWSTR b, LPVOID* c, PUINT d);

#endif
