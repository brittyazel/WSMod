// cmdline_supply - the custom_server rule: supply /auth and the rest when the caller gave none. Pure C
// (host-testable).
//
// The line it reads has already had the program name removed (by args_fixer). The rule:
//
//   in                                         result
//   /auth host /lang en                        unchanged (the caller gave its own)
//   /lang en /auth host                        unchanged (an /auth anywhere counts)
//   (empty)                                    <wanted>
//   /foo bar                                   <wanted> /foo bar   (extra arguments are kept)
//   /authNc x                                  <wanted> /authNc x  (only exactly /auth counts)
//
// The auth switch may start with '/', '-', or an en or em dash, as any switch the game reads, in any case.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CMDLINE_SUPPLY_H
#define WSMOD_CMDLINE_SUPPLY_H

#include <wchar.h>

/// Call with a command line and the arguments you want, to get the line with those supplied if it has no /auth.
///
/// @param in         The command line, without a program name.
/// @param wanted     The arguments to supply.
/// @param out        Receives the line.
/// @param out_count  Room in `out`, in characters, including the terminator.
/// @return False if the result does not fit.
[[nodiscard]] bool wsmod_cmdline_supply(const wchar_t* in, const wchar_t* wanted, wchar_t* out, size_t out_count);

#endif
