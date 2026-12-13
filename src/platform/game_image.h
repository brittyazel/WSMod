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

/// Where the game exe is loaded in this process (not always 0x140000000).
[[nodiscard]] uintptr_t wsmod_game_image_base();

/// Offset of the exe's entry point from the image base, read from its PE header.
[[nodiscard]] uint32_t wsmod_game_image_entry_rva();

/// Turns an image offset into a pointer.
///
/// @param rva     Offset from the image base.
/// @param length  How many bytes the caller will access there.
/// @return The pointer, or NULL if [rva, rva + length) is not inside the image.
[[nodiscard]] void* wsmod_game_image_rva_to_ptr(uint32_t rva, size_t length);

/// Tells whether an address is inside the game image.
///
/// @param address  The address to test.
/// @return True if it points inside the image.
[[nodiscard]] bool wsmod_game_image_contains(const void* address);

/// Gets the folder containing the host exe, without a trailing slash.
///
/// @param buffer  Receives the folder path.
/// @param size    Size of `buffer`, in bytes.
/// @return False if it does not fit.
[[nodiscard]] bool wsmod_game_image_directory(char* buffer, size_t size);

/// Gets the file name of the host exe, e.g. "WildStar64.exe".
///
/// @param buffer  Receives the file name.
/// @param size    Size of `buffer`, in bytes.
/// @return False if it does not fit.
[[nodiscard]] bool wsmod_game_image_file_name(char* buffer, size_t size);

#endif
