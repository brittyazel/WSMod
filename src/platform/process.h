// process - the command line this process was started with
//
// Reads the real command line and can make the game see a different one. The hook behind it is
// here, with the other raw Windows plumbing, so the features only decide *what* the line should be.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PROCESS_H
#define WSMOD_PROCESS_H

#include <wchar.h>

/// The process's real command line (UTF-16), as Windows reports it.
[[nodiscard]] const wchar_t* wsmod_process_command_line();

/// Makes the game see a different command line. Code inside the game image is told the command line
/// is `line`; every other caller (Windows, other DLLs) still gets the real one. Hooks
/// kernel32!GetCommandLineW.
///
/// @param line  The line to show the game. Must stay valid for the life of the process.
/// @return False if the hook cannot be installed.
[[nodiscard]] bool wsmod_process_override_command_line(wchar_t* line);

#endif
