// custom_server - the Custom Server feature
//
// Applies the "WildStar Custom Server" setting: normal command-line arguments always work, and the
// [custom_server] section of wsmod/settings.ini (Bezgelor by default) supplies them when none were given.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CUSTOM_SERVER_H
#define WSMOD_CUSTOM_SERVER_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_custom_server_feature;

#endif
