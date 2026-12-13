// game_image.c - facts about the running game exe
//
// Reads the PE header and process to report where the exe is loaded, its entry point, whether an
// address lies inside it, and the exe's folder and file name.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "game_image.h"

#include <string.h>
#include <windows.h>

// nt_headers: the exe's PE header, found through the DOS header at the start of the image.
static const IMAGE_NT_HEADERS* nt_headers() {
    const uint8_t* base = (const uint8_t*)wsmod_game_image_base();
    const IMAGE_DOS_HEADER* dos = (const IMAGE_DOS_HEADER*)base;
    return (const IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
}

// wsmod_game_image_base: where the game exe is loaded in this process (not always 0x140000000).
uintptr_t wsmod_game_image_base() {
    return (uintptr_t)GetModuleHandleW(nullptr);
}

// wsmod_game_image_entry_rva: offset of the exe's entry point, read from its PE header.
uint32_t wsmod_game_image_entry_rva() {
    return nt_headers()->OptionalHeader.AddressOfEntryPoint;
}

// wsmod_game_image_rva_to_ptr: turns an image offset into a pointer. NULL unless the whole range
// [rva, rva + length) lies inside the image (computed in 64 bits so it cannot overflow).
void* wsmod_game_image_rva_to_ptr(uint32_t rva, size_t length) {
    uint64_t end = (uint64_t)rva + length;
    if (end > nt_headers()->OptionalHeader.SizeOfImage) {
        return nullptr;
    }
    return (void*)(wsmod_game_image_base() + rva);
}

// wsmod_game_image_contains: true if `address` points inside the game image (used to tell who is calling).
bool wsmod_game_image_contains(const void* address) {
    uintptr_t a = (uintptr_t)address, base = wsmod_game_image_base();
    return a >= base && a - base < nt_headers()->OptionalHeader.SizeOfImage;
}

// host_path: full path of the running exe. False if it does not fit in `buffer`.
static bool host_path(char* buffer, size_t size) {
    DWORD n = GetModuleFileNameA(nullptr, buffer, (DWORD)size);
    return n > 0 && n < size;
}

// wsmod_game_image_directory: the exe's folder, without a trailing backslash.
bool wsmod_game_image_directory(char* buffer, size_t size) {
    if (!host_path(buffer, size)) {
        return false;
    }
    char* slash = strrchr(buffer, '\\');
    if (!slash) {
        return false;
    }
    *slash = '\0';
    return true;
}

// wsmod_game_image_file_name: the exe's file name, e.g. "WildStar64.exe".
bool wsmod_game_image_file_name(char* buffer, size_t size) {
    char path[MAX_PATH];
    if (!host_path(path, sizeof path)) {
        return false;
    }
    const char* slash = strrchr(path, '\\');
    const char* name = slash ? slash + 1 : path;
    if (strlen(name) >= size) {
        return false;
    }
    strcpy(buffer, name);
    return true;
}
