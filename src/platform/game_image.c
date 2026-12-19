// game_image.c - facts about the running game exe
//
// Reads the PE header and process to report where the exe is loaded, its entry point and sections, whether an
// address lies inside it, whether its code holds the expected bytes, and the exe's folder and file name.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "game_image.h"

#include "../utils/byte_pattern.h"

#include <windows.h>

#include <string.h>

/// Finds the exe's PE header through the DOS header at the start of the image.
///
/// @return The PE header.
static const IMAGE_NT_HEADERS* nt_headers() {
    const uint8_t* base = (const uint8_t*)wsmod_game_image_base();
    const IMAGE_DOS_HEADER* dos = (const IMAGE_DOS_HEADER*)base;
    return (const IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
}

/// Returns the main module's handle, which is the exe's load address.
uintptr_t wsmod_game_image_base() {
    return (uintptr_t)GetModuleHandleW(nullptr);
}

/// Reads AddressOfEntryPoint from the exe's PE header.
uint32_t wsmod_game_image_entry_rva() {
    return nt_headers()->OptionalHeader.AddressOfEntryPoint;
}

/// Adds the RVA to the image base after checking that [rva, rva + length) lies inside the image, computed in
/// 64 bits so it cannot overflow.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, const size_t length) {
    const uint64_t end = (uint64_t)rva + length;
    if (end > nt_headers()->OptionalHeader.SizeOfImage) {
        return nullptr;
    }
    return (void*)(wsmod_game_image_base() + rva);
}

/// Compares the bytes at the RVA, when they are inside the image.
bool wsmod_game_image_matches(const uint32_t rva, const void* bytes, const size_t size) {
    const void* code = wsmod_game_image_rva_to_ptr(rva, size);
    return code && memcmp(code, bytes, size) == 0;
}

/// Parses the pattern, then matches it against as many bytes as it has, when they are inside the image.
bool wsmod_game_image_matches_pattern(const uint32_t rva, const char* pattern) {
    WSModBytePattern expected;
    if (!wsmod_byte_pattern_parse(pattern, &expected)) {
        return false;
    }
    const uint8_t* code = wsmod_game_image_rva_to_ptr(rva, expected.len);
    return code && wsmod_byte_pattern_match(&expected, code);
}

/// Reads the section table that follows the PE header.
size_t wsmod_game_image_sections(WSModImageSection* out, const size_t max) {
    const IMAGE_NT_HEADERS* nt = nt_headers();
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    const size_t count = nt->FileHeader.NumberOfSections;
    for (size_t i = 0; i < count && i < max; i++) {
        out[i].start = (uint8_t*)(wsmod_game_image_base() + section[i].VirtualAddress);
        out[i].size = section[i].Misc.VirtualSize;
        out[i].executable = (section[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0;
    }
    return count;
}

/// The address less the image's base, when it is inside the image.
uint32_t wsmod_game_image_rva_of(const void* address) {
    return wsmod_game_image_contains(address) ? (uint32_t)((uintptr_t)address - wsmod_game_image_base()) : 0;
}

/// Compares the address with the image's base and size.
bool wsmod_game_image_contains(const void* address) {
    const uintptr_t a = (uintptr_t)address;
    const uintptr_t base = wsmod_game_image_base();
    return a >= base && a - base < nt_headers()->OptionalHeader.SizeOfImage;
}

/// Gets the full path of the running exe.
///
/// @param buffer  Receives the path.
/// @param size    Size of `buffer`, in bytes.
/// @return False if it does not fit.
static bool host_path(char* buffer, size_t size) {
    const DWORD n = GetModuleFileNameA(nullptr, buffer, (DWORD)size);
    return n > 0 && n < size;
}

/// Takes the exe's full path and cuts it at the last backslash.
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

/// Takes the part of the exe's full path after the last backslash.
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
