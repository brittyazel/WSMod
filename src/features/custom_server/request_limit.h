// request_limit - no web request of the game's may take for ever
//
// The game waits for the answer to a request without a limit (FUN_1401c39a0), and as it closes it waits for the thread
// that does. With a server that never answers the banners' request, as one whose port 80 is dropped by a firewall, the
// window was gone and the game hung for a minute or two. Each request gets a limit instead: it fails, and the game goes
// on without.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CUSTOM_SERVER_REQUEST_LIMIT_H
#define WSMOD_CUSTOM_SERVER_REQUEST_LIMIT_H

/// Call once during startup to have it so. If it cannot be, that is logged and the game waits as it did.
void wsmod_request_limit_install();

/// Gives a request of our own the same limits.
///
/// @param request  Its handle (winhttp's).
/// @return False if it did not get all.
[[nodiscard]] bool wsmod_request_limit_give(void* request);

#endif
