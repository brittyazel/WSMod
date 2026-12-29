// cmdline_supply - the custom_server rule: the line the game is started with, from what the player typed and what the
// settings give. Pure C (host-testable).
//
// The game starts only if the first word is /auth (or -auth) with a server behind it, does not log in without /authNc,
// and ends with an error without /realmDataCenterId; of two equal switches it takes the first (FUN_14000ac90,
// FUN_1401a4720).
// So the line is made of: /auth and its server, then what the typed line lacks, then the typed line as it is. The line
// this reads has already had the program name removed (by args_fixer). With the settings "/auth S /authNc N /lang en":
//
//   in                                         result
//   (empty)                                    /auth S /authNc N /lang en   (the settings' text as it is)
//   /lang fr                                   /auth S /authNc N /lang fr
//   /auth host                                 /auth host /authNc host /patcher host /lang en
//   /lang fr /auth host                        /auth host /authNc host /patcher host /lang fr
//   /auth host /authNc x /patcher y /lang fr   unchanged (it lacks nothing)
//
// The settings' custom_args is a typed line too, to the other keys of its section.
//
// A typed server is never mixed with the settings': the second login server and the patch server follow it. An /auth
// without a server counts as none.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CMDLINE_SUPPLY_H
#define WSMOD_CMDLINE_SUPPLY_H

#include <stddef.h>
#include <wchar.h>

/// Call to tell whether a command line names a server to join.
///
/// @param line  The command line.
/// @return True if it has an /auth with something behind it.
[[nodiscard]] bool wsmod_cmdline_names_server(const wchar_t* line);

/// Call with a typed command line and the settings' arguments to get the line for the game. A switch that starts with
/// a Unicode dash, which the game does not take for one, starts with '-' in it.
///
/// @param in         The typed command line, without a program name.
/// @param wanted     The settings' arguments; they start with /auth and its server.
/// @param out        Receives the line.
/// @param out_count  Room in `out`, in characters, including the terminator.
/// @return False if the result does not fit.
[[nodiscard]] bool wsmod_cmdline_supply(const wchar_t* in, const wchar_t* wanted, wchar_t* out, size_t out_count);

#endif
