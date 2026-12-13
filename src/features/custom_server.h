// custom_server.h - the Custom Server setting at startup
//
// Applies the "WildStar Custom Server" setting: normal command-line arguments always work, and
// wsmod/server.ini (Bezgelor by default) supplies them when none were given.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CUSTOM_SERVER_H
#define WSMOD_CUSTOM_SERVER_H

/// Call once at startup to apply the Custom Server setting. It takes no arguments, never fails the caller and
/// always logs what it did.
void wsmod_custom_server_apply();

#endif
