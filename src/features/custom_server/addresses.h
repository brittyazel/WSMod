// addresses - the web addresses the game has of its own, as the settings and the server want them. Pure C
// (host-testable).
//
// The command line names the login server, but the game takes four more addresses from its data and its program, all of
// a service that no longer exists: the store's banners, the crash reports and, for a few buttons, a page of the
// website. Each has a key in [custom_server]; left empty it is worked out from the server the game is started with.
// None of them is ever left as it was (an empty one means none): the game waits for the banners without a time limit,
// and hung for a minute or two as it was closed, for as long as the old name could not be found.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CUSTOM_SERVER_ADDRESSES_H
#define WSMOD_CUSTOM_SERVER_ADDRESSES_H

#include "options.h"

#include <wchar.h>

/// Longest address made here, including the terminator.
constexpr size_t WSMOD_SERVER_ADDRESS_SIZE = 512;

/// The addresses the game is given.
typedef struct {
    char auth[WSMOD_SERVER_ADDRESS_SIZE]; ///< The login server's name, without a port; empty if there is none to tell.
    char auth_nc[WSMOD_SERVER_ADDRESS_SIZE]; ///< The NCSoft login server's; the same.
    char banners[WSMOD_SERVER_ADDRESS_SIZE]; ///< The folder of the banners, with its last /; empty: none are asked for.
    char crash_reports[WSMOD_SERVER_ADDRESS_SIZE]; ///< Where crash reports are sent; empty: nowhere.
    char website[WSMOD_SERVER_ADDRESS_SIZE]; ///< What the buttons open; empty: nothing.
} WSModServerAddresses;

/// Call to work the addresses out.
///
/// @param options  The settings.
/// @param line     The command line the game will see: its /auth and /authNc are the servers it is started with.
/// @param out      Receives the addresses.
void wsmod_server_addresses(const WSModCustomServerOptions* options, const wchar_t* line, WSModServerAddresses* out);

#endif
