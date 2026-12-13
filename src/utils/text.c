// text.c - small string helpers
//
// Trimming, comment stripping and case-insensitive comparison.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "text.h"

#include <ctype.h>
#include <string.h>

/// Trims leading and trailing whitespace in place.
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

/// Compares two strings ignoring ASCII letter case. Used for file names, which Windows treats
/// case-insensitively.
int wsmod_text_compare_nocase(const char* a, const char* b) {
    while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

/// Cuts a line at the first '#' or ';' (the start of a comment), in place.
void wsmod_text_strip_comment(char* line) {
    char* comment = strpbrk(line, "#;");
    if (comment) {
        *comment = '\0';
    }
}
