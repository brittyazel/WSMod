// sender_tracer - diagnostic: which action in the game makes it send which message to the server
//
// Not a change to the game but a tool for mapping the protocol. It watches the two functions the game sends its
// messages to the server through, and writes one line to wsmod.log for every message: its number and where in the
// game's code it was sent from, optionally with the whole call stack. Nothing is changed in the game.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SENDER_TRACER_H
#define WSMOD_SENDER_TRACER_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. It hooks the two senders only if the game's code there is the build it
/// was written for, never fails the caller, and logs when it hooks nothing.
extern const WSModFeature wsmod_sender_tracer_feature;

#endif
