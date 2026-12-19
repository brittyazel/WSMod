// strip_program_name - the args_fixer rule. Pure C (host-testable).
//
// WildStar64.exe passes GetCommandLineW() to CommandLineToArgvW and expects argv[0] to be its first argument
// ("/auth"): the retail launcher starts it with NO program name in front. Started the normal Windows way (the
// program name first), it falls into launcher mode instead. So the rule is:
//
//   original                                   result
//   /auth host /lang en                        unchanged (already the retail form)
//   WildStar64.exe /auth other                 /auth other
//   "C:\...\WildStar64.exe" /lang fr           /lang fr
//   "C:\...\WildStar64.exe"                    (empty)
//
// A first word that starts like a switch ('/', '-', or an en or em dash) is an argument, not a program name, and is
// kept.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_STRIP_PROGRAM_NAME_H
#define WSMOD_STRIP_PROGRAM_NAME_H

#include <wchar.h>

/// Call with a command line to get it without the program name in front.
///
/// @param original   The command line.
/// @param out        Receives the line without the program name.
/// @param out_count  Room in `out`, in characters, including the terminator.
/// @return False if the result does not fit.
[[nodiscard]] bool wsmod_strip_program_name(const wchar_t* original, wchar_t* out, size_t out_count);

#endif
