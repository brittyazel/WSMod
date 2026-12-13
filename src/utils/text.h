// text.h - small string helpers
//
// Tiny generic helpers: trimming, comment stripping and case-insensitive comparison, used by the
// parsers and the loader. Lives in src/utils/, so it depends on nothing else in the project.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TEXT_H
#define WSMOD_TEXT_H

// Trims leading and trailing whitespace in place; returns the first kept character.
char* wsmod_text_trim(char* text);

// Cuts the line at the first '#' or ';' (comment start).
void wsmod_text_strip_comment(char* line);

// Case-insensitive (ASCII) comparison with the sign convention of strcmp. Used for file names, which
// Windows treats case-insensitively.
[[nodiscard]] int wsmod_text_compare_nocase(const char* a, const char* b);

#endif
