// event_tracer - diagnostic: which server message makes the game fire which Lua event
//
// Not a change to the game but a tool for mapping the protocol. It watches the function that handles each message
// from the server, and the function that fires a Lua event, and writes one line to wsmod.log for every event
// together with the number of the message being handled when it fired (or none, for events that come from the
// interface or a timer). Nothing is changed in the game.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_EVENT_TRACER_H
#define WSMOD_EVENT_TRACER_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. It hooks the two functions only if the game's code there is the build it
/// was written for, never fails the caller, and logs when it hooks nothing.
extern const WSModFeature wsmod_event_tracer_feature;

#endif
