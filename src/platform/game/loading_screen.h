// loading_screen - has the game's loading screen stay until what the features load is there too
//
// The game's loading screen (build 16042) goes once the world is ready and a least time of its own has passed. While a
// feature says that it is still loading, that time is made longer, and it is given back once none does. Never for
// longer than WSMOD_LONGEST_WAIT_MS: what does not come must not keep anyone out of the world.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_LOADING_SCREEN_H
#define WSMOD_GAME_LOADING_SCREEN_H

#include <stddef.h>

/// How many features can be waited for.
constexpr size_t WSMOD_MOST_WAITED_FOR = 4;

/// How long the screen can stay at most from when the first feature says that it is loading, in milliseconds, for all
/// of them together.
constexpr double WSMOD_LONGEST_WAIT_MS = 20000.0;

/// Tells whether a feature is still loading what should be there when the world is seen. Runs each frame of a loading
/// screen, on the thread that renders.
///
/// @return True if so; false also while it cannot know yet.
typedef bool WSModStillLoading();

/// Call from a feature's apply to have the loading screen wait for it too. The first call installs the hook.
///
/// @param name   The feature's name, for the log; kept.
/// @param still  The function that tells.
/// @return False if the game's code is not known, the hook cannot be installed, or too many are waited for. The reason
///         is in the log; the game is untouched.
[[nodiscard]] bool wsmod_loading_screen_wait_for(const char* name, WSModStillLoading* still);

#endif
