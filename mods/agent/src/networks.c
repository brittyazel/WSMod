// networks.c - the networks a test run may connect to (see networks.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "networks.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/// The longest entry of a list, including the terminator: an IPv6 address written in full, a slash and 3 digits.
constexpr int MAX_ENTRY = 48;

/// Reads a whole decimal number with at most `max_digits` digits and no sign.
///
/// @param text        The digits.
/// @param length      How many characters to read.
/// @param max_digits  The most digits accepted.
/// @param out         Receives the number.
/// @return False if the text is empty, too long, or has anything but digits.
static bool read_decimal(const char* text, const size_t length, const size_t max_digits, unsigned* out) {
    if (length == 0 || length > max_digits) {
        return false;
    }
    unsigned value = 0;
    for (size_t i = 0; i < length; i++) {
        if (!isdigit((unsigned char)text[i])) {
            return false;
        }
        value = value * 10 + (unsigned)(text[i] - '0');
    }
    *out = value;
    return true;
}

/// Reads a dotted quad: four numbers from 0 to 255 separated by dots.
///
/// @param text  The address.
/// @param out   Receives its 4 bytes.
/// @return False if the text is not a dotted quad.
static bool read_ipv4(const char* text, uint8_t* out) {
    const char* part = text;
    for (int i = 0; i < 4; i++) {
        const char* end = part + strcspn(part, ".");
        const bool last = i == 3;
        if (last != (*end == '\0')) {
            return false; // fewer or more than four parts
        }
        unsigned value = 0;
        if (!read_decimal(part, (size_t)(end - part), 3, &value) || value > 255) {
            return false;
        }
        out[i] = (uint8_t)value;
        part = end + 1;
    }
    return true;
}

/// Reads one group of an IPv6 address: one to four hex digits.
///
/// @param text    The group.
/// @param length  Its length.
/// @param out     Receives its value.
/// @return False if it is not one to four hex digits.
static bool read_group(const char* text, const size_t length, unsigned* out) {
    if (length == 0 || length > 4) {
        return false;
    }
    unsigned value = 0;
    for (size_t i = 0; i < length; i++) {
        const int digit = (unsigned char)text[i];
        if (!isxdigit(digit)) {
            return false;
        }
        value = value * 16 + (unsigned)(isdigit(digit) ? digit - '0' : tolower(digit) - 'a' + 10);
    }
    *out = value;
    return true;
}

/// Reads groups separated by single colons into 16-bit values.
///
/// @param text    The groups (may be empty).
/// @param length  The text's length.
/// @param groups  Receives the values.
/// @param max     How many `groups` can hold.
/// @param count   Receives how many were read.
/// @return False if a group is bad or there are more than `max`.
static bool read_groups(const char* text, const size_t length, unsigned* groups, const size_t max, size_t* count) {
    *count = 0;
    if (length == 0) {
        return true;
    }
    size_t start = 0;
    while (true) {
        size_t end = start;
        while (end < length && text[end] != ':') {
            end++;
        }
        if (*count >= max || !read_group(text + start, end - start, &groups[*count])) {
            return false;
        }
        (*count)++;
        if (end == length) {
            return true;
        }
        start = end + 1;
    }
}

/// Reads an IPv6 address: eight groups, or fewer with "::" standing for the zero groups left out.
///
/// @param text  The address.
/// @param out   Receives its 16 bytes.
/// @return False if the text is not an IPv6 address.
static bool read_ipv6(const char* text, uint8_t* out) {
    unsigned head[8];
    unsigned tail[8];
    size_t head_count = 0;
    size_t tail_count = 0;
    const size_t length = strlen(text);

    const char* gap = strstr(text, "::");
    if (gap) {
        if (strstr(gap + 1, "::")) {
            return false; // "::" may stand for one run of zero groups only
        }
        const size_t head_length = (size_t)(gap - text);
        const char* rest = gap + 2;
        if (!read_groups(text, head_length, head, 8, &head_count) ||
            !read_groups(rest, length - head_length - 2, tail, 8, &tail_count) || head_count + tail_count > 7) {
            return false;
        }
    }
    else if (!read_groups(text, length, head, 8, &head_count) || head_count != 8) {
        return false;
    }

    unsigned groups[8] = {};
    for (size_t i = 0; i < head_count; i++) {
        groups[i] = head[i];
    }
    for (size_t i = 0; i < tail_count; i++) {
        groups[8 - tail_count + i] = tail[i];
    }
    for (size_t i = 0; i < 8; i++) {
        out[2 * i] = (uint8_t)(groups[i] >> 8);
        out[2 * i + 1] = (uint8_t)(groups[i] & 0xFF);
    }
    return true;
}

/// A dotted quad is IPv4; anything with a colon is IPv6.
bool agent_networks_parse_address(const char* text, AgentAddress* out) {
    memset(out, 0, sizeof *out);
    if (strchr(text, ':')) {
        out->family = AGENT_IPV6;
        return read_ipv6(text, out->bytes);
    }
    out->family = AGENT_IPV4;
    return read_ipv4(text, out->bytes);
}

/// Reads one network: an address, a slash and a prefix length that fits the address's family.
///
/// @param text  The entry, already trimmed.
/// @param out   Receives the network.
/// @return False if it is not a network.
static bool read_network(const char* text, AgentNetwork* out) {
    char address[MAX_ENTRY];
    const char* slash = strchr(text, '/');
    if (!slash || (size_t)(slash - text) >= sizeof address) {
        return false;
    }
    memcpy(address, text, (size_t)(slash - text));
    address[slash - text] = '\0';
    if (!agent_networks_parse_address(address, &out->address)) {
        return false;
    }
    const unsigned most = out->address.family == AGENT_IPV4 ? 32 : 128;
    return read_decimal(slash + 1, strlen(slash + 1), 3, &out->prefix_bits) && out->prefix_bits <= most;
}

/// Splits the list at commas, trims each entry and reads it.
bool agent_networks_parse(const char* text, AgentNetwork* out, const size_t max, size_t* count,
                                  char* err, const size_t err_size) {
    *count = 0;
    err[0] = '\0';
    const char* entry = text;
    while (true) {
        const char* end = entry + strcspn(entry, ",");
        // trim the spaces around the entry
        const char* first = entry;
        const char* last = end;
        while (first < last && *first == ' ') {
            first++;
        }
        while (last > first && last[-1] == ' ') {
            last--;
        }
        const size_t length = (size_t)(last - first);
        char trimmed[MAX_ENTRY];
        if (length == 0 || length >= sizeof trimmed) {
            snprintf(err, err_size, "network %zu is empty or too long", *count + 1);
            return false;
        }
        memcpy(trimmed, first, length);
        trimmed[length] = '\0';
        if (*count >= max) {
            snprintf(err, err_size, "more than %zu networks", max);
            return false;
        }
        if (!read_network(trimmed, &out[*count])) {
            snprintf(err, err_size, "not a network with a prefix length (such as 127.0.0.0/8): %s", trimmed);
            return false;
        }
        (*count)++;
        if (*end == '\0') {
            return true;
        }
        entry = end + 1;
    }
}

/// Tells whether the first `bits` bits of two byte strings are the same.
///
/// @param left   One.
/// @param right  The other.
/// @param bits   How many leading bits to compare.
/// @return True if they match.
static bool same_prefix(const uint8_t* left, const uint8_t* right, const unsigned bits) {
    const unsigned whole = bits / 8;
    if (memcmp(left, right, whole) != 0) {
        return false;
    }
    const unsigned rest = bits % 8;
    if (rest == 0) {
        return true;
    }
    const uint8_t mask = (uint8_t)(0xFF << (8 - rest));
    return (left[whole] & mask) == (right[whole] & mask);
}

/// Turns ::ffff:a.b.c.d into a.b.c.d, then compares the address with each network of its family.
bool agent_networks_contain(const AgentNetwork* networks, const size_t count,
                                    const AgentAddress* address) {
    static const uint8_t mapped_prefix[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};
    AgentAddress checked = *address;
    if (checked.family == AGENT_IPV6 && memcmp(checked.bytes, mapped_prefix, sizeof mapped_prefix) == 0) {
        checked.family = AGENT_IPV4;
        memmove(checked.bytes, checked.bytes + 12, 4);
        memset(checked.bytes + 4, 0, 12);
    }
    for (size_t i = 0; i < count; i++) {
        if (networks[i].address.family == checked.family &&
            same_prefix(networks[i].address.bytes, checked.bytes, networks[i].prefix_bits)) {
            return true;
        }
    }
    return false;
}
