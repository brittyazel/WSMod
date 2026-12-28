// custom_server - the Custom Server feature
//
// Applies the "WildStar Custom Server" setting: the [custom_server] section of wsmod/settings.ini (Bezgelor by default)
// says where the game finds all that a server provides. It supplies the command-line arguments when none were given
// (normal ones always work), and leads the web addresses the game has of its own to that server.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CUSTOM_SERVER_H
#define WSMOD_CUSTOM_SERVER_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_custom_server_feature;

#endif
