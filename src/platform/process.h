// process - facts about this process
//
// The command line it was started with, the machine's physical and logical CPUs, and ending it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PROCESS_H
#define WSMOD_PROCESS_H

#include <stdint.h>
#include <wchar.h>

/// Call to read the command line the process was really started with. Note that once a feature overrides what
/// the game sees, this still returns the real line.
///
/// @return The command line, as GetCommandLineW gives it (owned by the process; do not free it).
[[nodiscard]] const wchar_t* wsmod_process_command_line();

/// Call to count the machine's physical cores (each core once, however many threads it runs).
///
/// @return The number of cores, or 0 if Windows cannot tell.
[[nodiscard]] uint32_t wsmod_process_physical_cores();

/// Call to count the machine's logical CPUs, as GetSystemInfo reports them (what the game sizes its job system by).
///
/// @return The number, at least 1.
[[nodiscard]] uint32_t wsmod_process_logical_cpus();

/// Call to end the process while the game has not started yet, once the player was told why.
[[noreturn]] void wsmod_process_end();

#endif
