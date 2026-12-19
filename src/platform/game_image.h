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
///
/// @return The image base (0x140000000 under Wine; a randomised address on Windows).
[[nodiscard]] uintptr_t wsmod_game_image_base();

/// Call to find where the exe starts running, as an offset from the image base.
///
/// @return The entry point's RVA, from the exe's PE header.
[[nodiscard]] uint32_t wsmod_game_image_entry_rva();

/// Call to turn an RVA from the decompilation into a pointer you can read or patch, passing how many bytes you
/// will touch. A nullptr result means the range is outside the image.
///
/// @param rva     Offset from the image base.
/// @param length  How many bytes the caller will access there.
/// @return The pointer, or nullptr if [rva, rva + length) is not inside the image.
[[nodiscard]] void* wsmod_game_image_rva_to_ptr(uint32_t rva, size_t length);

/// Call to check that the game's code at `rva` is what a hook expects, before hooking it: a different build of the
/// game is then left alone.
///
/// @param rva    Offset from the image base.
/// @param bytes  What should be there (usually the function's first 16 bytes).
/// @param size   How many bytes.
/// @return True if [rva, rva + size) is inside the image and holds `bytes`.
[[nodiscard]] bool wsmod_game_image_matches(uint32_t rva, const void* bytes, size_t size);

/// Call, as wsmod_game_image_matches, when what should be there is written as a byte pattern, such as a function's
/// prologue with its addresses left open: "48 89 5C 24 ?? 57".
///
/// @param rva      Offset from the image base.
/// @param pattern  The pattern text (see utils/byte_pattern.h).
/// @return True if the pattern is well formed, its bytes are inside the image, and they match.
[[nodiscard]] bool wsmod_game_image_matches_pattern(uint32_t rva, const char* pattern);

/// One section of the image, as the PE header lists it.
typedef struct {
    uint8_t* start; ///< Where it is loaded.
    size_t size; ///< Its size in memory (VirtualSize).
    bool executable; ///< Code (IMAGE_SCN_MEM_EXECUTE).
} WSModImageSection;

/// Call to go through the image's sections, to search the ones that hold data, say.
///
/// @param out  Receives up to `max` sections, in the header's order.
/// @param max  Room in `out`.
/// @return How many sections the image has (more than `max` if they did not all fit).
[[nodiscard]] size_t wsmod_game_image_sections(WSModImageSection* out, size_t max);

/// Call to turn an address inside the image, such as a return address, into its RVA.
///
/// @param address  The address.
/// @return Its offset from the image base, or 0 if it is not inside the image.
[[nodiscard]] uint32_t wsmod_game_image_rva_of(const void* address);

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
