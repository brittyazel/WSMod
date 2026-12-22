// connection_guard - the game connects only to the networks the agent was built with
//
// The client is told where the world server is by the server, and fetches banners and the like from addresses of its
// own, so checking the login server's name is not enough. The agent replaces Winsock's ways to open a connection with
// checks that refuse any IPv4 or IPv6 address off the agent's networks, as an unreachable network (WSAENETUNREACH):
// connect and WSAConnect, through WSModApi's hook_install_api, and ConnectEx, which is not exported: programs get it
// from WSAIoctl, so WSAIoctl hands out the guarded one instead. Every refused address is logged once, so the launcher
// can report what tried to leave the machine.
//
// Not covered: name lookups (the resolver asks its DNS servers outside the process under Wine, and through the system
// service on Windows), and datagrams sent with sendto to an address never connected to. Checked under Wine; on
// Windows, WinHTTP's own connections are untested.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_AGENT_CONNECTION_GUARD_H
#define WSMOD_AGENT_CONNECTION_GUARD_H

#include "../../../include/wsmod_api.h"
#include "networks.h"

#include <stddef.h>

/// Call once, from WSModInit, to refuse every connection off the given networks from then on.
///
/// @param api       The loader's API, with hook_install_api.
/// @param networks  The networks connections may go to (copied).
/// @param count     How many there are, at most AGENT_MAX_NETWORKS.
/// @return False if any function could not be replaced; the run must then end, since connections it should refuse
///         could get through.
bool agent_connection_guard_install(const WSModApi* api, const AgentNetwork* networks, size_t count);

#endif
