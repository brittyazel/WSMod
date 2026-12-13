// game_image - facts about the host executable (WildStar64.exe) loaded in this process.
//
// Everything the mod system addresses is an RVA (offset from the image base),
// converted to a real pointer here, so relocation never matters.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_IMAGE_H
#define WSMOD_GAME_IMAGE_H

#include <stddef.h>
#include <stdint.h>

// Where the game exe is loaded in this process (not always 0x140000000).
[[nodiscard]] uintptr_t wsmod_game_image_base();
// Offset of the exe's entry point, from its PE header.
[[nodiscard]] uint32_t wsmod_game_image_entry_rva();

// Pointer to image offset `rva`, or NULL if [rva, rva + length) is not inside the image.
[[nodiscard]] void* wsmod_game_image_rva_to_ptr(uint32_t rva, size_t length);

// True if `address` points inside the game image.
[[nodiscard]] bool wsmod_game_image_contains(const void* address);

// Folder containing the host exe, without trailing slash. False if it does not fit in `size`.
[[nodiscard]] bool wsmod_game_image_directory(char* buffer, size_t size);

// File name of the host exe, e.g. "WildStar64.exe".
[[nodiscard]] bool wsmod_game_image_file_name(char* buffer, size_t size);

#endif
