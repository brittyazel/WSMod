// text.c - small string helpers
//
// Trimming, comment stripping and case-insensitive comparison.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "text.h"

#include <ctype.h>
#include <string.h>

/// Skips leading whitespace and cuts trailing whitespace in place.
char* wsmod_text_trim(char* text) {
    while (isspace((unsigned char)*text)) {
        text++;
    }
    char* end = text + strlen(text);
    while (end > text && isspace((unsigned char)end[-1])) {
        *--end = '\0';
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
