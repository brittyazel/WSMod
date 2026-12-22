// networks - the networks a test run may connect to, and whether an address is on one. Pure C (host-testable).
//
// The agent lets the game connect only to the networks it was built with (loopback, unless mods/agent/networks.local
// widens it; see mods/agent/meson.build), so a run can reach a server the launcher started on this machine and nothing else. The list is part
// of the agent's build, not of the launcher's settings: whoever can edit those cannot widen it.
//
// The list is written as networks with prefix lengths, separated by commas: "127.0.0.0/8,::1/128". IPv4 addresses
// are dotted quads; IPv6 addresses are groups of hex digits separated by colons, with "::" for one run of zero
// groups. An IPv6 address of the form ::ffff:a.b.c.d (an IPv4 address in IPv6 form) is checked as that IPv4 address.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_AGENT_NETWORKS_H
#define WSMOD_AGENT_NETWORKS_H

#include <stddef.h>
#include <stdint.h>

/// The most networks a build may allow.
constexpr int AGENT_MAX_NETWORKS = 16;

/// An address family: what kind of address the bytes hold.
typedef enum {
    AGENT_IPV4 = 4, ///< 4 bytes.
    AGENT_IPV6 = 6, ///< 16 bytes.
} AgentFamily;

/// An address: its family and its bytes, in network order (only the first 4 are used for IPv4).
typedef struct {
    AgentFamily family;
    uint8_t bytes[16];
} AgentAddress;

/// A network: an address and how many of its leading bits a member shares with it.
typedef struct {
    AgentAddress address;
    unsigned prefix_bits; ///< At most 32 for IPv4, 128 for IPv6.
} AgentNetwork;

/// Call to read a list of networks, such as the one a build was made with.
///
/// @param text      The list: networks with prefix lengths, separated by commas (spaces around them are allowed).
/// @param out       Receives the networks.
/// @param max       How many `out` can hold.
/// @param count     Receives how many were read.
/// @param err       Receives a one-line message naming the bad entry on failure.
/// @param err_size  Size of `err`, in bytes.
/// @return False if the list is empty, too long, or has an entry that is not a network.
[[nodiscard]] bool agent_networks_parse(const char* text, AgentNetwork* out, size_t max,
                                                size_t* count, char* err, size_t err_size);

/// Call to read one address written as text, such as a server named by its address.
///
/// @param text  The address: a dotted quad or an IPv6 address, without a prefix length.
/// @param out   Receives the address.
/// @return False if the text is not an address.
[[nodiscard]] bool agent_networks_parse_address(const char* text, AgentAddress* out);

/// Call to tell whether an address is on one of a list of networks.
///
/// @param networks  The networks.
/// @param count     How many there are.
/// @param address   The address. An IPv4 address in IPv6 form (::ffff:a.b.c.d) is checked as the IPv4 address.
/// @return True if the address is on one of them.
[[nodiscard]] bool agent_networks_contain(const AgentNetwork* networks, size_t count,
                                                  const AgentAddress* address);

#endif
