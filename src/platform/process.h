// process - facts about this process
//
// The command line it was started with, and the machine's physical cores.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PROCESS_H
#define WSMOD_PROCESS_H

#include <stdint.h>
#include <wchar.h>

/// Call to read the command line the process was really started with. Note that once a feature overrides what
/// the game sees, this still returns the real line.
[[nodiscard]] const wchar_t* wsmod_process_command_line();

/// Call to count the machine's physical cores (each core once, however many threads it runs).
///
/// @return The number of cores, or 0 if Windows cannot tell.
[[nodiscard]] uint32_t wsmod_process_physical_cores();

#endif
