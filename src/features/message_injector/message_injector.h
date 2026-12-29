// message_injector - diagnostic: capture one server message and hand the game a copy of it again
//
// For testing what the game does with a message. It watches the game's message handler for the message number in
// diagnostics.ini and keeps a copy of the decoded message the first time it passes, writing its bytes to wsmod.log so
// the layout can be read. With `deliver = yes` it later hands the game that copy, optionally with bytes changed, as
// if the server had just sent it. Off by default, and does nothing at all unless `id` is set.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_MESSAGE_INJECTOR_H
#define WSMOD_MESSAGE_INJECTOR_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. It refuses to start if the game's message handler is not the build it
/// was written for, never fails the caller, and logs what it does.
extern const WSModFeature wsmod_message_injector_feature;

#endif
