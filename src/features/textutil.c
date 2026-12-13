// textutil.c - string helpers for the parsers
//
// Trimming and comment stripping shared by the manifest and server-config parsers.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "textutil.h"

#include <ctype.h>
#include <string.h>

// wsmod_text_trim: strips leading and trailing whitespace in place and returns the first kept character.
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

// wsmod_text_compare_nocase: like strcmp, but letters compare equal whatever their case.
int wsmod_text_compare_nocase(const char* a, const char* b) {
    while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

// wsmod_text_strip_comment: cuts the line at the first # or ; (the start of a comment).
void wsmod_text_strip_comment(char* line) {
    char* comment = strpbrk(line, "#;");
    if (comment) {
        *comment = '\0';
    }
}
