// process - facts about this process
//
// The command line it was started with, and whether it runs under Wine.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PROCESS_H
#define WSMOD_PROCESS_H

#include <wchar.h>

/// Call to read the command line the process was really started with. Note that once a feature overrides what
/// the game sees, this still returns the real line.
[[nodiscard]] const wchar_t* wsmod_process_command_line();

/// Call to tell whether the process runs under Wine (Linux/macOS) rather than on real Windows.
[[nodiscard]] bool wsmod_process_is_wine();

#endif
