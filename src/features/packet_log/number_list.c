// number_list.c - parse and search a list of message numbers
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "number_list.h"

#include "../../utils/text.h"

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
    const char* cursor = text;
    while (true) {
        while (isspace((unsigned char)*cursor)) {
            cursor++;
        }
        const char* stop = strchr(cursor, ',');
        const char* end = stop ? stop : cursor + strlen(cursor);
        while (end > cursor && isspace((unsigned char)end[-1])) {
            end--;
        }
        if (end > cursor) {
            char piece[16];
            if ((size_t)(end - cursor) >= sizeof piece) {
                snprintf(err, err_size, "not a message number: %.*s", (int)(end - cursor), cursor);
                return false;
            }
            memcpy(piece, cursor, (size_t)(end - cursor));
            piece[end - cursor] = '\0';
            uint64_t value = 0;
            if (!wsmod_text_to_number(piece, &value) || value > 0xffff) {
                snprintf(err, err_size, "not a message number from 0 to 0xffff: %s", piece);
                return false;
            }
            if (out->count >= WSMOD_NUMBER_LIST_MAX) {
                snprintf(err, err_size, "more than %llu numbers", (unsigned long long)WSMOD_NUMBER_LIST_MAX);
                return false;
            }
            out->numbers[out->count] = (uint16_t)value;
            out->count++;
        }
        else if (stop) {
            snprintf(err, err_size, "an empty entry between commas");
            return false;
        }
        if (!stop) {
            return true;
        }
        cursor = stop + 1;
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
