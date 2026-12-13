// text.h - small string helpers
//
// Tiny generic helpers: trimming, comment stripping and case-insensitive comparison, used by the
// parsers and the loader. Lives in src/utils/, so it depends on nothing else in the project.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TEXT_H
#define WSMOD_TEXT_H

/// Trims leading and trailing whitespace in place.
///
/// @param text  The string to trim; modified.
/// @return The first kept character (a pointer into `text`).
char* wsmod_text_trim(char* text);

/// Cuts a line at the first '#' or ';' (the start of a comment), in place.
///
/// @param line  The line to cut; modified.
void wsmod_text_strip_comment(char* line);

/// Compares two strings ignoring ASCII letter case. Used for file names, which Windows treats
/// case-insensitively.
///
/// @param a  First string.
/// @param b  Second string.
/// @return Negative, zero or positive, like strcmp.
[[nodiscard]] int wsmod_text_compare_nocase(const char* a, const char* b);

#endif
