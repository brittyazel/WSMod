// text.h - small string helpers
//
// Tiny generic helpers: trimming, comment stripping and case-insensitive comparison, used by the
// parsers and the loader. Lives in src/utils/, so it depends on nothing else in the project.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TEXT_H
#define WSMOD_TEXT_H

/// Call to strip surrounding whitespace from a string you own. Use the returned pointer, not the original,
/// since leading whitespace is skipped.
///
/// @param text  The string to trim; modified.
/// @return The first kept character (a pointer into `text`).
char* wsmod_text_trim(char* text);

/// Call on a line read from an ini-style file to remove a trailing comment (everything from the first '#' or ';').
///
/// @param line  The line to cut; modified.
void wsmod_text_strip_comment(char* line);

/// Use to compare file or executable names without regard to case. The result is signed like strcmp.
///
/// @param left   First string.
/// @param right  Second string.
/// @return Negative, zero or positive, like strcmp.
[[nodiscard]] int wsmod_text_compare_nocase(const char* left, const char* right);

#endif
