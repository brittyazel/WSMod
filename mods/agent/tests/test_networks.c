// test_networks.c - host unit tests of the agent's `networks` (where a test run may connect)
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer (mods/agent/tests/meson.build). Run: meson test -C
// buildDir agent/networks
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../src/networks.h"

#include <stdio.h>
#include <string.h>

/// How many checks failed so far.
static int failures;

/// A check: prints its file, line and condition if it fails, counts the failure, and goes on.
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

/// Prints "all tests passed", or "FAILED" if any check failed.
///
/// @return main's exit code: 0 if every check passed, 1 if any failed.
static int check_report() {
    puts(failures ? "FAILED" : "all tests passed");
    return failures != 0;
}

/// Tells whether an address written as text is on one of the networks of a list.
///
/// @param list     The networks, as a build gives them.
/// @param address  The address.
/// @return True if the list and the address read and the address is on one of the networks.
static bool on(const char* list, const char* address) {
    AgentNetwork networks[AGENT_MAX_NETWORKS];
    size_t count = 0;
    char err[128];
    AgentAddress parsed;
    if (!agent_networks_parse(list, networks, AGENT_MAX_NETWORKS, &count, err, sizeof err) ||
        !agent_networks_parse_address(address, &parsed)) {
        printf("FAIL could not read '%s' or '%s'\n", list, address);
        failures++;
        return false;
    }
    return agent_networks_contain(networks, count, &parsed);
}

/// Checks that a list is refused with a message that contains `expected`.
///
/// @param list      The networks.
/// @param expected  Part of the message.
static void expect_bad_list(const char* list, const char* expected) {
    AgentNetwork networks[4];
    size_t count = 0;
    char err[128];
    const bool read = agent_networks_parse(list, networks, 4, &count, err, sizeof err);
    if (read || !strstr(err, expected)) {
        printf("FAIL bad list: '%s' -> read=%d, '%s' (wanted a message with '%s')\n", list, read, err, expected);
        failures++;
    }
}

/// The default list allows loopback and nothing else, in both families and in IPv4-in-IPv6 form.
static void test_loopback() {
    const char* list = "127.0.0.0/8,::1/128";
    CHECK(on(list, "127.0.0.1"));
    CHECK(on(list, "127.255.255.254"));
    CHECK(on(list, "::1"));
    CHECK(on(list, "0:0:0:0:0:0:0:1"));
    CHECK(!on(list, "128.0.0.1"));
    CHECK(!on(list, "10.0.0.1"));
    CHECK(!on(list, "::2"));
    CHECK(!on(list, "2001:db8::1"));
    CHECK(!on(list, "0.0.0.0"));

    // an IPv4 address in IPv6 form, as a resolver gives it, counts as the IPv4 address
    AgentNetwork networks[2];
    size_t count = 0;
    char err[64];
    CHECK(agent_networks_parse(list, networks, 2, &count, err, sizeof err) && count == 2);
    AgentAddress mapped = {.family = AGENT_IPV6};
    const uint8_t mapped_loopback[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 127, 0, 0, 1};
    memcpy(mapped.bytes, mapped_loopback, sizeof mapped.bytes);
    CHECK(agent_networks_contain(networks, count, &mapped));
    mapped.bytes[12] = 8;
    CHECK(!agent_networks_contain(networks, count, &mapped));
}

/// Prefixes that end inside a byte, a private podman network, and spaces in the list.
static void test_prefixes() {
    CHECK(on("10.88.0.0/16", "10.88.3.4"));
    CHECK(!on("10.88.0.0/16", "10.89.0.1"));
    CHECK(on("192.168.4.0/22", "192.168.7.255"));
    CHECK(!on("192.168.4.0/22", "192.168.8.0"));
    CHECK(on("fd00::/8", "fd12:3456::1"));
    CHECK(!on("fd00::/8", "fe80::1"));
    CHECK(on("0.0.0.0/0", "8.8.8.8")); // the builder's own choice, if they make it
    CHECK(on(" 127.0.0.0/8 , 10.0.0.0/8 ", "10.1.2.3"));
    CHECK(on("1:2:3:4:5:6:7:8/128", "1:2:3:4:5:6:7:8"));
    CHECK(on("1::8/128", "1:0:0:0:0:0:0:8"));
}

/// Bad lists and bad addresses are refused.
static void test_bad() {
    expect_bad_list("", "network 1 is empty");
    expect_bad_list("127.0.0.0/8,", "network 2 is empty");
    expect_bad_list("127.0.0.1", "not a network");
    expect_bad_list("127.0.0.0/33", "not a network");
    expect_bad_list("::1/129", "not a network");
    expect_bad_list("127.0.0/8", "not a network");
    expect_bad_list("127.0.0.0.0/8", "not a network");
    expect_bad_list("256.0.0.0/8", "not a network");
    expect_bad_list("127.0.0.0/-1", "not a network");
    expect_bad_list("1::2::3/128", "not a network");
    expect_bad_list("12345::/16", "not a network");
    expect_bad_list("1:2:3:4:5:6:7:8:9/128", "not a network");
    expect_bad_list("localhost/8", "not a network");
    expect_bad_list("1.0.0.0/8,2.0.0.0/8,3.0.0.0/8,4.0.0.0/8,5.0.0.0/8", "more than 4 networks");

    AgentAddress address;
    CHECK(!agent_networks_parse_address("", &address));
    CHECK(!agent_networks_parse_address("1.2.3", &address));
    CHECK(!agent_networks_parse_address("1.2.3.4.", &address));
    CHECK(!agent_networks_parse_address("01234.1.1.1", &address));
    CHECK(!agent_networks_parse_address(":1", &address));
    CHECK(!agent_networks_parse_address("1:", &address));
    CHECK(!agent_networks_parse_address(":::", &address));
    CHECK(!agent_networks_parse_address("1:2:3:4:5:6:7:8::", &address));
    CHECK(!agent_networks_parse_address("g::1", &address));
    CHECK(!agent_networks_parse_address("::ffff:127.0.0.1", &address)); // a dotted quad inside IPv6 is not read
    CHECK(agent_networks_parse_address("::", &address) && address.family == AGENT_IPV6);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_loopback();
    test_prefixes();
    test_bad();
    return check_report();
}
