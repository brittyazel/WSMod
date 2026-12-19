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
/// version.def. Forwards it to the real VERSION.dll unchanged.
///
/// @param filename  The file whose version information is read.
/// @param handle    Ignored by Windows.
/// @param length    Size of `data`, in bytes.
/// @param data      Receives the version information.
/// @return Nonzero on success; FALSE (last error ERROR_PROC_NOT_FOUND) if the real DLL lacks the function.
BOOL WINAPI proxy_GetFileVersionInfoA(LPCSTR filename, DWORD handle, DWORD length, LPVOID data);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoW here, through the export table in
/// version.def. Forwards it to the real VERSION.dll unchanged.
///
/// @param filename  The file whose version information is read.
/// @param handle    Ignored by Windows.
/// @param length    Size of `data`, in bytes.
/// @param data      Receives the version information.
/// @return Nonzero on success; FALSE (last error ERROR_PROC_NOT_FOUND) if the real DLL lacks the function.
BOOL WINAPI proxy_GetFileVersionInfoW(LPCWSTR filename, DWORD handle, DWORD length, LPVOID data);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoExA here, through the export table in
/// version.def. Forwards it to the real VERSION.dll unchanged.
///
/// @param flags     The FILE_VER_GET_* flags.
/// @param filename  The file whose version information is read.
/// @param handle    Ignored by Windows.
/// @param length    Size of `data`, in bytes.
/// @param data      Receives the version information.
/// @return Nonzero on success; FALSE (last error ERROR_PROC_NOT_FOUND) if the real DLL lacks the function.
BOOL WINAPI proxy_GetFileVersionInfoExA(DWORD flags, LPCSTR filename, DWORD handle, DWORD length, LPVOID data);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoExW here, through the export table in
/// version.def. Forwards it to the real VERSION.dll unchanged.
///
/// @param flags     The FILE_VER_GET_* flags.
/// @param filename  The file whose version information is read.
/// @param handle    Ignored by Windows.
/// @param length    Size of `data`, in bytes.
/// @param data      Receives the version information.
/// @return Nonzero on success; FALSE (last error ERROR_PROC_NOT_FOUND) if the real DLL lacks the function.
BOOL WINAPI proxy_GetFileVersionInfoExW(DWORD flags, LPCWSTR filename, DWORD handle, DWORD length, LPVOID data);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoSizeA here, through the export table in
/// version.def. Forwards it to the real VERSION.dll unchanged.
///
/// @param filename  The file whose version information is read.
/// @param handle    Receives 0.
/// @return The size of the version information in bytes, or 0 on failure (or if the real DLL lacks the function).
DWORD WINAPI proxy_GetFileVersionInfoSizeA(LPCSTR filename, LPDWORD handle);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoSizeW here, through the export table in
/// version.def. Forwards it to the real VERSION.dll unchanged.
///
/// @param filename  The file whose version information is read.
/// @param handle    Receives 0.
/// @return The size of the version information in bytes, or 0 on failure (or if the real DLL lacks the function).
DWORD WINAPI proxy_GetFileVersionInfoSizeW(LPCWSTR filename, LPDWORD handle);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoSizeExA here, through the export table in
/// version.def. Forwards it to the real VERSION.dll unchanged.
///
/// @param flags     The FILE_VER_GET_* flags.
/// @param filename  The file whose version information is read.
/// @param handle    Receives 0.
/// @return The size of the version information in bytes, or 0 on failure (or if the real DLL lacks the function).
DWORD WINAPI proxy_GetFileVersionInfoSizeExA(DWORD flags, LPCSTR filename, LPDWORD handle);
/// Not called by name: Windows routes the game's call to GetFileVersionInfoSizeExW here, through the export table in
/// version.def. Forwards it to the real VERSION.dll unchanged.
///
/// @param flags     The FILE_VER_GET_* flags.
/// @param filename  The file whose version information is read.
/// @param handle    Receives 0.
/// @return The size of the version information in bytes, or 0 on failure (or if the real DLL lacks the function).
DWORD WINAPI proxy_GetFileVersionInfoSizeExW(DWORD flags, LPCWSTR filename, LPDWORD handle);
/// Not called by name: Windows routes the game's call to VerFindFileA here, through the export table in
/// version.def. Forwards it to the real VERSION.dll unchanged.
///
/// @param flags                   VFFF_ISSHAREDFILE, or 0.
/// @param file_name               The file to look for.
/// @param windows_dir             The Windows folder.
/// @param app_dir                 The installing program's folder.
/// @param current_dir             Receives the folder that holds the current version of the file.
/// @param current_dir_length      Room in `current_dir`, in characters; receives the length used.
/// @param destination_dir         Receives the folder the file should be installed in.
/// @param destination_dir_length  Room in `destination_dir`, in characters; receives the length used.
/// @return The real function's VFF_* bits; if the real DLL lacks the function, 0 with both directories
///         given back empty (last error ERROR_PROC_NOT_FOUND).
DWORD WINAPI proxy_VerFindFileA(DWORD flags, LPCSTR file_name, LPCSTR windows_dir, LPCSTR app_dir, LPSTR current_dir,
                                PUINT current_dir_length, LPSTR destination_dir, PUINT destination_dir_length);
/// Not called by name: Windows routes the game's call to VerFindFileW here, through the export table in
/// version.def. Forwards it to the real VERSION.dll unchanged.
///
/// @param flags                   VFFF_ISSHAREDFILE, or 0.
/// @param file_name               The file to look for.
/// @param windows_dir             The Windows folder.
/// @param app_dir                 The installing program's folder.
/// @param current_dir             Receives the folder that holds the current version of the file.
/// @param current_dir_length      Room in `current_dir`, in characters; receives the length used.
/// @param destination_dir         Receives the folder the file should be installed in.
/// @param destination_dir_length  Room in `destination_dir`, in characters; receives the length used.
/// @return The real function's VFF_* bits; if the real DLL lacks the function, 0 with both directories
///         given back empty (last error ERROR_PROC_NOT_FOUND).
DWORD WINAPI proxy_VerFindFileW(DWORD flags, LPCWSTR file_name, LPCWSTR windows_dir, LPCWSTR app_dir,
                                LPWSTR current_dir, PUINT current_dir_length, LPWSTR destination_dir,
                                PUINT destination_dir_length);
/// Not called by name: Windows routes the game's call to VerInstallFileA here, through the export table in
/// version.def. Forwards it to the real VERSION.dll unchanged.
///
/// @param flags                  The VIFF_* flags.
/// @param source_file_name       The file to install, in `source_dir`.
/// @param destination_file_name  Its name once installed.
/// @param source_dir             The folder it is copied from.
/// @param destination_dir        The folder it is installed in.
/// @param current_dir            The folder of its current version, from VerFindFile.
/// @param temp_file              Receives the name of the temporary copy, if one is left.
/// @param temp_file_length       Room in `temp_file`, in characters; receives the length used.
/// @return The real function's VIF_* bits (0 is success); VIF_CANNOTREADSRC if the real DLL lacks the
///         function (last error ERROR_PROC_NOT_FOUND), so a caller sees that nothing was installed.
DWORD WINAPI proxy_VerInstallFileA(DWORD flags, LPCSTR source_file_name, LPCSTR destination_file_name,
                                   LPCSTR source_dir, LPCSTR destination_dir, LPCSTR current_dir, LPSTR temp_file,
                                   PUINT temp_file_length);
/// Not called by name: Windows routes the game's call to VerInstallFileW here, through the export table in
/// version.def. Forwards it to the real VERSION.dll unchanged.
///
/// @param flags                  The VIFF_* flags.
/// @param source_file_name       The file to install, in `source_dir`.
/// @param destination_file_name  Its name once installed.
/// @param source_dir             The folder it is copied from.
/// @param destination_dir        The folder it is installed in.
/// @param current_dir            The folder of its current version, from VerFindFile.
/// @param temp_file              Receives the name of the temporary copy, if one is left.
/// @param temp_file_length       Room in `temp_file`, in characters; receives the length used.
/// @return The real function's VIF_* bits (0 is success); VIF_CANNOTREADSRC if the real DLL lacks the
///         function (last error ERROR_PROC_NOT_FOUND), so a caller sees that nothing was installed.
DWORD WINAPI proxy_VerInstallFileW(DWORD flags, LPCWSTR source_file_name, LPCWSTR destination_file_name,
                                   LPCWSTR source_dir, LPCWSTR destination_dir, LPCWSTR current_dir, LPWSTR temp_file,
                                   PUINT temp_file_length);
/// Not called by name: Windows routes the game's call to VerLanguageNameA here, through the export table in
/// version.def. Forwards it to the real VERSION.dll unchanged.
///
/// @param language_id    The language identifier.
/// @param buffer         Receives the language's name.
/// @param buffer_length  Room in `buffer`, in characters.
/// @return The length of the name, or 0 on failure (or if the real DLL lacks the function).
DWORD WINAPI proxy_VerLanguageNameA(DWORD language_id, LPSTR buffer, DWORD buffer_length);
/// Not called by name: Windows routes the game's call to VerLanguageNameW here, through the export table in
/// version.def. Forwards it to the real VERSION.dll unchanged.
///
/// @param language_id    The language identifier.
/// @param buffer         Receives the language's name.
/// @param buffer_length  Room in `buffer`, in characters.
/// @return The length of the name, or 0 on failure (or if the real DLL lacks the function).
DWORD WINAPI proxy_VerLanguageNameW(DWORD language_id, LPWSTR buffer, DWORD buffer_length);
/// Not called by name: Windows routes the game's call to VerQueryValueA here, through the export table in
/// version.def. Forwards it to the real VERSION.dll unchanged.
///
/// @param block      Version information from GetFileVersionInfo.
/// @param sub_block  The value to read, such as "\\" for the fixed file information.
/// @param buffer     Receives a pointer to the value, inside `block`.
/// @param length     Receives the value's length.
/// @return Nonzero if the value exists; FALSE (last error ERROR_PROC_NOT_FOUND) if the real DLL lacks the function.
BOOL WINAPI proxy_VerQueryValueA(LPCVOID block, LPCSTR sub_block, LPVOID* buffer, PUINT length);
/// Not called by name: Windows routes the game's call to VerQueryValueW here, through the export table in
/// version.def. Forwards it to the real VERSION.dll unchanged.
///
/// @param block      Version information from GetFileVersionInfo.
/// @param sub_block  The value to read, such as "\\" for the fixed file information.
/// @param buffer     Receives a pointer to the value, inside `block`.
/// @param length     Receives the value's length.
/// @return Nonzero if the value exists; FALSE (last error ERROR_PROC_NOT_FOUND) if the real DLL lacks the function.
BOOL WINAPI proxy_VerQueryValueW(LPCVOID block, LPCWSTR sub_block, LPVOID* buffer, PUINT length);

#endif
