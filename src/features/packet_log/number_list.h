// number_list - a short list of message numbers from diagnostics.ini
//
// Reads text such as `0x111, 0x98b, 2` into a list and answers whether a number is in it. Pure text handling, tested
// on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_NUMBER_LIST_H
#define WSMOD_NUMBER_LIST_H

#include <stddef.h>
#include <stdint.h>

/// How many numbers a list can hold.
constexpr size_t WSMOD_NUMBER_LIST_MAX = 64;

/// A list of message numbers.
typedef struct WSModNumberList {
    size_t count;
    uint16_t numbers[WSMOD_NUMBER_LIST_MAX];
} WSModNumberList;

/// Call to read a comma-separated list of numbers, each decimal or 0x hex from 0 to 0xffff. Empty text, or nullptr, is
/// an empty list.
///
/// @param text      NUL-terminated text, or nullptr.
/// @param out       Receives the list.
/// @param err       Receives a one-line message on failure.
/// @param err_size  Size of `err`, in bytes.
/// @return False if the text has a mistake; `out` is then not to be used.
[[nodiscard]] bool wsmod_number_list_parse(const char* text, WSModNumberList* out, char* err, size_t err_size);

/// Call to ask whether a number is in the list.
///
/// @param list    The list.
/// @param number  The number to look for.
/// @return True if it is there.
[[nodiscard]] bool wsmod_number_list_contains(const WSModNumberList* list, uint16_t number);

#endif
