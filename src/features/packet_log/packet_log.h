// packet_log - diagnostic: the game's packets in the clear
//
// The game encrypts everything it sends and decrypts everything it receives with one cipher object per connection.
// This watches those two functions and writes each packet's number, length, and first bytes to wsmod.log as the game
// sees them: decrypted on the way in, before encryption on the way out. It also writes each cipher's key the first
// time it is used, so the cipher can be checked against another implementation. Nothing is changed in the game.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PACKET_LOG_H
#define WSMOD_PACKET_LOG_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. It hooks the two functions only if the game's code there is the build it
/// was written for, never fails the caller, and logs when it hooks nothing.
extern const WSModFeature wsmod_packet_log_feature;

#endif
