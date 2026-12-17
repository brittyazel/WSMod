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

/// Call to get the address the game exe is loaded at; add an RVA to it to get a pointer.
[[nodiscard]] uintptr_t wsmod_game_image_base();

/// Call to find where the exe starts running, as an offset from the image base.
[[nodiscard]] uint32_t wsmod_game_image_entry_rva();

/// Call to turn an RVA from the decompilation into a pointer you can read or patch, passing how many bytes you
/// will touch. A nullptr result means the range is outside the image.
///
/// @param rva     Offset from the image base.
/// @param length  How many bytes the caller will access there.
/// @return The pointer, or nullptr if [rva, rva + length) is not inside the image.
[[nodiscard]] void* wsmod_game_image_rva_to_ptr(uint32_t rva, size_t length);

/// Call to find out whether an address, such as a return address, belongs to the game's own code.
///
/// @param address  The address to test.
/// @return True if it points inside the image.
[[nodiscard]] bool wsmod_game_image_contains(const void* address);

/// Call to get the game's install folder, e.g. to find the loader's own files.
///
/// @param buffer  Receives the folder path.
/// @param size    Size of `buffer`, in bytes.
/// @return False if it does not fit.
[[nodiscard]] bool wsmod_game_image_directory(char* buffer, size_t size);

/// Call to get the exe's file name, e.g. to check that the loader was loaded by the game and not by another
/// program.
///
/// @param buffer  Receives the file name.
/// @param size    Size of `buffer`, in bytes.
/// @return False if it does not fit.
[[nodiscard]] bool wsmod_game_image_file_name(char* buffer, size_t size);

#endif
