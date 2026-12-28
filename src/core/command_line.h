// command_line - what command line the game is shown
//
// Several features may want to change the command line the game sees (remove the program name, supply
// arguments). They cannot each hook GetCommandLineW, so they add a step here instead: a function from one line to
// the next. After every feature has run, startup calls wsmod_command_line_commit, which runs the steps in the
// order they were added and, if the result differs from the real line, has the game shown it (through the
// platform layer).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_COMMAND_LINE_H
#define WSMOD_COMMAND_LINE_H

#include <stddef.h>
#include <wchar.h>

/// A step: reads the line it is given and writes the line the next step (or the game) gets.
///
/// @param in         The line so far.
/// @param out        Receives the new line.
/// @param out_count  Room in `out`, in characters, including the terminator.
/// @return False if the result does not fit; the step is then skipped and the line stays as it was.
typedef bool (*WSModCommandLineStep)(const wchar_t* in, wchar_t* out, size_t out_count);

/// Call from a feature's apply to add a step. Steps run in the order they were added.
///
/// @param step  The step.
/// @return False if there is no room for another step.
[[nodiscard]] bool wsmod_command_line_add_step(WSModCommandLineStep step);

/// Call from a feature's apply to learn what line the game will see, by the steps added so far: those of args_fixer and
/// custom_server for every feature listed after them.
///
/// @param out        Receives the line.
/// @param out_count  Room in `out`, in characters, including the terminator.
/// @return False if it does not fit.
[[nodiscard]] bool wsmod_command_line_so_far(wchar_t* out, size_t out_count);

/// Call once, after every feature has run, to run the steps and have the game shown the result. Does nothing
/// if no step was added or the line did not change.
void wsmod_command_line_commit();

#endif
