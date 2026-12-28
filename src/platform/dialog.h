// dialog - telling the player something in a window
//
// For what the player has to know and would not find in wsmod.log: that the game cannot start as it was set up. It
// waits for the player, so only while the game starts, on its main thread.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DIALOG_H
#define WSMOD_DIALOG_H

/// Call to show a text in a window over the others, and wait until the player has closed it. It is logged as well.
///
/// @param text  The text, as UTF-8; at most about 1,000 characters.
void wsmod_dialog_show(const char* text);

#endif
