// cmdline_rewrite - decides what command line the game should see. Pure C (host-testable).
//
// WildStar64.exe passes GetCommandLineW() to CommandLineToArgvW and expects argv[0] to be
// "/auth": the retail launcher starts it with NO program name in front. Started the normal
// Windows way (program name first), it falls into launcher mode instead. So:
//
//   original                                   result
//   /auth host /lang en                        unchanged (already the retail form)
//   WildStar64.exe /auth other                 /auth other        (normal arguments work: name dropped)
//   "C:\...\WildStar64.exe"                    <wanted>           (no arguments: supplemented)
//   WildStar64.exe /foo                        <wanted> /foo      (extra arguments are kept)
//
// `wanted` may be NULL, meaning "supplement nothing": the program name is still dropped in front of
// explicit /auth arguments, and anything else is returned unchanged.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CMDLINE_REWRITE_H
#define WSMOD_CMDLINE_REWRITE_H

#include <wchar.h>

/// Call with the process's command line and the arguments you want, to get the line the game should be given.
/// Rules and examples are at the top of this file.
///
/// @param original   The command line the process was started with.
/// @param wanted     The argument string to supplement when none were given, or NULL for none.
/// @param out        Receives the command line the game should see.
/// @param out_count  Room in `out`, in characters, including the terminator.
/// @return False if the result does not fit.
[[nodiscard]] bool wsmod_cmdline_rewrite(const wchar_t* original, const wchar_t* wanted, wchar_t* out,
                                         size_t out_count);

#endif
