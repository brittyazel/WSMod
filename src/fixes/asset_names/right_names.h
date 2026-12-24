// right_names - files the game asks for by a wrong name, and where they are. Pure C (host-testable).
//
// The game's data (its tables, models and interface files) and its code name some files that are not in its archives:
// a folder misspelt ("Missles"), a letter lost, a path pasted twice, a file moved without a change to what uses it. The
// list has those of which there is no doubt what was meant: tools/find_missing_files.py finds the candidates, and each
// was looked at before it went in.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ASSET_NAMES_RIGHT_NAMES_H
#define WSMOD_ASSET_NAMES_RIGHT_NAMES_H

#include <stddef.h>
#include <stdint.h>

/// One file.
typedef struct {
    const char* wrong; ///< What the game asks for.
    const char* right; ///< What the file is called.
} WSModAssetName;

/// The files, by `wrong` in lower case.
extern const WSModAssetName WSMOD_ASSET_NAMES[];
/// How many there are.
extern const size_t WSMOD_ASSET_NAME_COUNT;

/// Call with a name the game found no file for. Capitals do not count, and / is as good as \\, as in the game.
///
/// @param name  The name, in UTF-16 (the game's wchar_t); nullptr for none.
/// @return Its place in WSMOD_ASSET_NAMES, or -1 if it is not a name known to be wrong.
[[nodiscard]] int wsmod_asset_names_find(const uint16_t* name);

#endif
