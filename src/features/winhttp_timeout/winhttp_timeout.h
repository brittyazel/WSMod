// winhttp_timeout - a fix for the game waiting forever on a web request
//
// While running, the game fetches assets over HTTP (WinHTTP). Its code waits for each request with no time limit,
// so a request that never gets an answer blocks whatever waits on it; at shutdown that is the game's main thread,
// and the window freezes (seen under Wine). This puts a time limit on every request the game opens, so a stalled
// request fails after a few seconds and the game carries on. With log_requests = yes it also logs each request's
// host, verb and path, to show which one the server does not answer.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_WINHTTP_TIMEOUT_H
#define WSMOD_WINHTTP_TIMEOUT_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. It only touches requests opened from the game's own code, and if
/// the hook cannot be installed it logs that and the game runs as before.
extern const WSModFeature wsmod_winhttp_timeout_feature;

#endif
