// command_line - showing the game a different command line
//
// Hooks kernel32!GetCommandLineW so that callers in the game's image get the line given here, while every
// other caller still gets the real one. The decision of what the line should be belongs to core and features.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_COMMAND_LINE_H
#define WSMOD_GAME_COMMAND_LINE_H

#include <stddef.h>
#include <wchar.h>

/// The longest line that can be shown, including the terminator. Windows' own limit is 32767; the game's arguments are
/// far shorter.
constexpr size_t WSMOD_GAME_COMMAND_LINE_MAX = 2048;

/// Call once to have the game see `line` as its command line. The text is copied.
///
/// @param line  The line, NUL-terminated.
/// @return False if the hook cannot be installed or the line is too long (the game keeps the real line).
[[nodiscard]] bool wsmod_game_command_line_show(const wchar_t* line);

#endif
