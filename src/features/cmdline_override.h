// cmdline_override - makes the game see a different command line.
//
// Works out the line the game should see (rules in cmdline_rewrite.h) and has only the game shown it;
// Windows and other DLLs still see the real one (the hook itself is in platform/process.c). If the real
// command line is already in the form the game expects, nothing is overridden.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CMDLINE_OVERRIDE_H
#define WSMOD_CMDLINE_OVERRIDE_H

#include <wchar.h>

// Works out the command line the game should see and, if it differs from the real one, overrides it
// for the game. `wanted_args` is supplemented when no arguments were given; NULL supplements nothing
// (normal "/auth ..." arguments after the program name are still made to work).
[[nodiscard]] bool wsmod_cmdline_override_apply(const wchar_t* wanted_args);

#endif
