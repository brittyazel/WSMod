// dll.c - loading a DLL and finding its exports
//
// Thin wrappers over LoadLibraryExA and GetProcAddress, and a look at a DLL file's headers.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "dll.h"

#include <windows.h>

/// The furthest a real DLL's PE headers start into the file; keeps the offsets below from overflowing a LONG.
static constexpr LONG MAX_HEADERS_OFFSET = 0x10000000;

/// Loads the DLL and reports GetLastError if it fails. LOAD_WITH_ALTERED_SEARCH_PATH looks for the DLLs it needs
/// in its own folder first (a mod's own helpers, or a C++ runtime shipped beside it), not only the game's.
WSModDll* wsmod_dll_load(const char* path, unsigned long* error) {
    const HMODULE module = LoadLibraryExA(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module && error) {
        *error = GetLastError();
    }
    return (WSModDll*)module;
}

/// Looks the name up with GetProcAddress and returns it as a plain pointer.
void* wsmod_dll_export(WSModDll* dll, const char* name) {
    return (void*)GetProcAddress((HMODULE)dll, name);
}

/// Loads the DLL by name (from the system's search path, as the game does), then looks the export up.
void* wsmod_dll_system_export(const wchar_t* module, const char* name) {
    const HMODULE loaded = LoadLibraryW(module);
    return loaded ? (void*)GetProcAddress(loaded, name) : nullptr;
}

/// Reads `size` bytes at `offset` of an open file.
///
/// @param file    The file.
/// @param offset  Where to read.
/// @param out     Receives the bytes.
/// @param size    How many.
/// @return False unless all of them were read.
static bool read_at(const HANDLE file, const LONG offset, void* out, const DWORD size) {
    DWORD read = 0;
    return SetFilePointer(file, offset, nullptr, FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
        ReadFile(file, out, size, &read, nullptr) && read == size;
}

/// Reads the DOS header's e_lfanew, then the "PE\0\0" signature and the file header after it.
bool wsmod_dll_file_is_x64(const char* path) {
    const HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                                    nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    IMAGE_DOS_HEADER dos;
    DWORD signature = 0;
    IMAGE_FILE_HEADER header;
    const bool read = read_at(file, 0, &dos, sizeof dos) && dos.e_magic == IMAGE_DOS_SIGNATURE &&
        dos.e_lfanew > 0 && dos.e_lfanew < MAX_HEADERS_OFFSET &&
        read_at(file, dos.e_lfanew, &signature, sizeof signature) &&
        read_at(file, dos.e_lfanew + (LONG)sizeof signature, &header, sizeof header);
    CloseHandle(file);
    return read && signature == IMAGE_NT_SIGNATURE && header.Machine == IMAGE_FILE_MACHINE_AMD64 &&
        (header.Characteristics & IMAGE_FILE_DLL) != 0;
}
