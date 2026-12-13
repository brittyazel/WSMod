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
BOOL WINAPI proxy_GetFileVersionInfoA(LPCSTR filename, DWORD handle, DWORD length, LPVOID data);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoW here, through the export table in
/// version.def.
BOOL WINAPI proxy_GetFileVersionInfoW(LPCWSTR filename, DWORD handle, DWORD length, LPVOID data);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoExA here, through the export table in
/// version.def.
BOOL WINAPI proxy_GetFileVersionInfoExA(DWORD flags, LPCSTR filename, DWORD handle, DWORD length, LPVOID data);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoExW here, through the export table in
/// version.def.
BOOL WINAPI proxy_GetFileVersionInfoExW(DWORD flags, LPCWSTR filename, DWORD handle, DWORD length, LPVOID data);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoSizeA here, through the export table in
/// version.def.
DWORD WINAPI proxy_GetFileVersionInfoSizeA(LPCSTR filename, LPDWORD handle);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoSizeW here, through the export table in
/// version.def.
DWORD WINAPI proxy_GetFileVersionInfoSizeW(LPCWSTR filename, LPDWORD handle);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoSizeExA here, through the export table in
/// version.def.
DWORD WINAPI proxy_GetFileVersionInfoSizeExA(DWORD flags, LPCSTR filename, LPDWORD handle);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoSizeExW here, through the export table in
/// version.def.
DWORD WINAPI proxy_GetFileVersionInfoSizeExW(DWORD flags, LPCWSTR filename, LPDWORD handle);
/// Not called by name: Windows routes the game's call to VerFindFileA here, through the export table in
/// version.def.
DWORD WINAPI proxy_VerFindFileA(DWORD flags, LPCSTR file_name, LPCSTR windows_dir, LPCSTR app_dir, LPSTR current_dir,
                                PUINT current_dir_length, LPSTR destination_dir, PUINT destination_dir_length);
/// Not called by name: Windows routes the game's call to VerFindFileW here, through the export table in
/// version.def.
DWORD WINAPI proxy_VerFindFileW(DWORD flags, LPCWSTR file_name, LPCWSTR windows_dir, LPCWSTR app_dir,
                                LPWSTR current_dir, PUINT current_dir_length, LPWSTR destination_dir,
                                PUINT destination_dir_length);
/// Not called by name: Windows routes the game's call to VerInstallFileA here, through the export table in
/// version.def.
DWORD WINAPI proxy_VerInstallFileA(DWORD flags, LPCSTR source_file_name, LPCSTR destination_file_name,
                                   LPCSTR source_dir, LPCSTR destination_dir, LPCSTR current_dir, LPSTR temp_file,
                                   PUINT temp_file_length);
/// Not called by name: Windows routes the game's call to VerInstallFileW here, through the export table in
/// version.def.
DWORD WINAPI proxy_VerInstallFileW(DWORD flags, LPCWSTR source_file_name, LPCWSTR destination_file_name,
                                   LPCWSTR source_dir, LPCWSTR destination_dir, LPCWSTR current_dir, LPWSTR temp_file,
                                   PUINT temp_file_length);
/// Not called by name: Windows routes the game's call to VerLanguageNameA here, through the export table in
/// version.def.
DWORD WINAPI proxy_VerLanguageNameA(DWORD language_id, LPSTR buffer, DWORD buffer_length);
/// Not called by name: Windows routes the game's call to VerLanguageNameW here, through the export table in
/// version.def.
DWORD WINAPI proxy_VerLanguageNameW(DWORD language_id, LPWSTR buffer, DWORD buffer_length);
/// Not called by name: Windows routes the game's call to VerQueryValueA here, through the export table in
/// version.def.
BOOL WINAPI proxy_VerQueryValueA(LPCVOID block, LPCSTR sub_block, LPVOID* buffer, PUINT length);
/// Not called by name: Windows routes the game's call to VerQueryValueW here, through the export table in
/// version.def.
BOOL WINAPI proxy_VerQueryValueW(LPCVOID block, LPCWSTR sub_block, LPVOID* buffer, PUINT length);

#endif
