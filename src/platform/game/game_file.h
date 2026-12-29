// game_file - the game's own files, read as the game reads them
//
// Through FUN_1401b6d00 (build 16042), which finds a file in the archives or on the disk, unpacks it, and hands it out
// in a buffer object. Any thread can.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_GAME_FILE_H
#define WSMOD_GAME_GAME_FILE_H

#include <stddef.h>
#include <stdint.h>

/// A file in memory.
typedef struct {
    const void* bytes; ///< nullptr: there is no such file, or nothing in it.
    size_t size;
    void* buffer; ///< The game's object.
} WSModGameFile;

/// Call once, before reading any: checks the game's code.
///
/// @return False if it is not the build this knows.
[[nodiscard]] bool wsmod_game_file_known();

/// Call to read a file.
///
/// @param name  Its name, as the game has it ("Map\\Eastern\\Eastern.3848.area").
/// @return It; close it.
[[nodiscard]] WSModGameFile wsmod_game_file_open(const uint16_t* name);

/// Call to give its memory back.
///
/// @param file  What wsmod_game_file_open returned, also if there was none.
void wsmod_game_file_close(const WSModGameFile* file);

#endif
