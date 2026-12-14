// number_list.c - parse and search a list of message numbers
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "number_list.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/// Splits the text at commas and reads each piece as a number.
bool wsmod_number_list_parse(const char* text, WSModNumberList* out, char* err, const size_t err_size) {
    out->count = 0;
    if (!text) {
        return true;
    }
    const char* p = text;
    while (true) {
        while (isspace((unsigned char)*p)) {
            p++;
        }
        const char* stop = strchr(p, ',');
        const char* end = stop ? stop : p + strlen(p);
        while (end > p && isspace((unsigned char)end[-1])) {
            end--;
        }
        if (end > p) {
            char piece[16];
            if ((size_t)(end - p) >= sizeof piece) {
                snprintf(err, err_size, "not a message number: %.*s", (int)(end - p), p);
                return false;
            }
            memcpy(piece, p, (size_t)(end - p));
            piece[end - p] = '\0';
            char* number_end = nullptr;
            const unsigned long value = strtoul(piece, &number_end, 0);
            if (*number_end != '\0' || piece[0] == '-' || value > 0xffff) {
                snprintf(err, err_size, "not a message number from 0 to 0xffff: %s", piece);
                return false;
            }
            if (out->count >= WSMOD_NUMBER_LIST_MAX) {
                snprintf(err, err_size, "more than %llu numbers", (unsigned long long)WSMOD_NUMBER_LIST_MAX);
                return false;
            }
            out->numbers[out->count++] = (uint16_t)value;
        }
        else if (stop) {
            snprintf(err, err_size, "an empty entry between commas");
            return false;
        }
        if (!stop) {
            return true;
        }
        p = stop + 1;
    }
}

/// Linear search; the list is short.
bool wsmod_number_list_contains(const WSModNumberList* list, const uint16_t number) {
    for (size_t i = 0; i < list->count; i++) {
        if (list->numbers[i] == number) {
            return true;
        }
    }
    return false;
}
