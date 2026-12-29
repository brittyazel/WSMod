// text.c - small string helpers
//
// Trimming, comment stripping, number reading, and case-insensitive comparison.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "text.h"

#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

/// Skips leading whitespace and cuts trailing whitespace in place.
char* wsmod_text_trim(char* text) {
    while (isspace((unsigned char)*text)) {
        text++;
    }
    char* end = text + strlen(text);
    while (end > text && isspace((unsigned char)end[-1])) {
        end--;
        *end = '\0';
    }
    return text;
}

/// Compares the strings character by character, lowercasing ASCII letters first.
int wsmod_text_compare_nocase(const char* left, const char* right) {
    while (*left && tolower((unsigned char)*left) == tolower((unsigned char)*right)) {
        left++;
        right++;
    }
    return tolower((unsigned char)*left) - tolower((unsigned char)*right);
}

/// Cuts the line in place at the first '#' or ';'.
void wsmod_text_strip_comment(char* line) {
    char* comment = strpbrk(line, "#;");
    if (comment) {
        *comment = '\0';
    }
}

/// Reads decimal, or hex after 0x; strtoull's own base 0 would read a leading 0 as octal.
bool wsmod_text_to_number(const char* text, uint64_t* out) {
    const bool hex = text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
    const char* digits = hex ? text + 2 : text;
    const unsigned char first = (unsigned char)digits[0];
    if (hex ? !isxdigit(first) : !isdigit(first)) {
        return false; // empty, a sign, or a space: strtoull would take those
    }
    char* end = nullptr;
    errno = 0;
    const unsigned long long value = strtoull(digits, &end, hex ? 16 : 10);
    if (*end != '\0' || errno == ERANGE) {
        return false;
    }
    *out = value;
    return true;
}
