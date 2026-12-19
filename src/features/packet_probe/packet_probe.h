// packet_probe - diagnostic: what the game's receive function is handed for each server message
//
// Not a change to the game but a tool for learning how a received message reaches the game's code, so that one can
// later be delivered by hand. It watches the function that takes each decoded message from the server and, for the
// first few messages, writes the raw bytes of the objects the function is given to wsmod.log; with log_ids it also
// logs every message's number. Nothing is changed in the game.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PACKET_PROBE_H
#define WSMOD_PACKET_PROBE_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. It hooks the receive function only if the game's code there is the build
/// it was written for, never fails the caller and logs when it hooks nothing.
extern const WSModFeature wsmod_packet_probe_feature;

#endif
