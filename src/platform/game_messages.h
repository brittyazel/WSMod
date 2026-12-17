// game_messages - watching, and delivering, the messages the game handles
//
// The game has one function that handles each decoded message from the server: (game object, an int, message number,
// message). This module owns the single hook on it, so that several features can watch messages without hooking the
// same function twice, and one can hand the game a message of its own. The hook is installed only if the function
// starts with the bytes this build is known to have.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_MESSAGES_H
#define WSMOD_GAME_MESSAGES_H

#include <stddef.h>
#include <stdint.h>

/// A watcher of messages. Both functions run on the game's thread, around the game's own handling, and must be quick.
/// Either may be nullptr.
typedef struct WSModMessageObserver {
    /// Runs before the game handles a message.
    ///
    /// @param context  The `context` field below.
    /// @param id       The message's number.
    /// @param message  The decoded message, which the game is about to read. Do not keep the pointer.
    /// @return A value handed back to `after` for this same message, so nested messages keep their own.
    uint64_t (*before)(void* context, uint32_t id, void* message);

    /// Runs after the game has handled a message.
    ///
    /// @param context  The `context` field below.
    /// @param token    What `before` returned for this message, or 0 if it is nullptr.
    /// @param id       The message's number.
    /// @param message  The message, which the game may have changed or freed things behind.
    void (*after)(void* context, uint64_t token, uint32_t id, void* message);

    void* context; ///< Passed to both functions.
} WSModMessageObserver;

/// How many observers can be registered.
constexpr size_t WSMOD_MAX_MESSAGE_OBSERVERS = 4;

/// Call from a feature's apply to be told about every message the game handles. The first call installs the hook.
/// The observer is copied, so it can live on the stack.
///
/// @param observer  The functions to run.
/// @return False if the game's code is not the build this was written for, if the hook cannot be installed, or if
///         there are already WSMOD_MAX_MESSAGE_OBSERVERS observers. The reason is in the log; the game is untouched.
[[nodiscard]] bool wsmod_game_messages_observe(const WSModMessageObserver* observer);

/// Call to make the game handle a message of your own, as if it had just arrived from the server. Call it from the
/// game's thread (from inside an observer), never from one of your own, and never for a message you cannot lay out
/// exactly as the game's unpacking would have. A message the game has to free or whose fields point elsewhere needs
/// those things to be valid. Observers see the message, so the caller can tell it from a real one.
///
/// @param id       The message's number.
/// @param message  The decoded message, in the game's own layout. It must stay valid for the call.
/// @param result   Receives the game's result. May be nullptr.
/// @return False if nothing was done: no hook, or the game has not handled any message yet (the game object it
///         needs is learned from the first one).
[[nodiscard]] bool wsmod_game_messages_deliver(uint32_t id, void* message, uint64_t* result);

#endif
