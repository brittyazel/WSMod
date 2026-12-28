// closing - told when the game closes, before it frees what WSMod's threads may be using
//
// Once its loop has ended the game takes everything down on its main thread (FUN_140012c10): its data tables, its files,
// and at last (FUN_140008490, also when it ends without its loop) its memory. Only then does it end the process, and
// with it the threads of WSMod. One that still read a file or a table by the game's own functions crashed it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_CLOSING_H
#define WSMOD_GAME_CLOSING_H

/// Runs on the game's main thread, before anything is freed; may run twice. It must not wait without a limit.
typedef void WSModClosing();

/// Call during startup to be told.
///
/// @param closing  What to run.
/// @return False if another is told already, or the game's code is not the build this knows (logged).
[[nodiscard]] bool wsmod_closing_tell(WSModClosing* closing);

#endif
