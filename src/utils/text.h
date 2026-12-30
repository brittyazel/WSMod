// text.h - small string helpers
//
// Tiny generic helpers: trimming, comment stripping, number reading, and case-insensitive comparison, used by the
// parsers and the loader. Lives in src/utils/, so it depends on nothing else in the project.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TEXT_H
#define WSMOD_TEXT_H

#include <stdint.h>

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

/// Call to read a whole number written in decimal or as 0x hex. A leading 0 is decimal, not octal: "0111" is 111.
///
/// @param text  The text, with nothing before or after the number (no sign, no spaces).
/// @param out   Receives the number; left as it is on failure.
/// @return False unless the whole text is a number that fits in 64 bits.
[[nodiscard]] bool wsmod_text_to_number(const char* text, uint64_t* out);

/// Use to compare file or executable names without regard to case. The result is signed like strcmp.
///
/// @param left   First string.
/// @param right  Second string.
/// @return Negative, zero, or positive, like strcmp.
[[nodiscard]] int wsmod_text_compare_nocase(const char* left, const char* right);

/// Call to read a hex digit.
///
/// @param letter  The character.
/// @return Its value, 0 to 15, or -1 if it is none.
[[nodiscard]] static inline int wsmod_text_hex_digit(const char letter) {
    if (letter >= '0' && letter <= '9') {
        return letter - '0';
    }
    if (letter >= 'a' && letter <= 'f') {
        return letter - 'a' + 10;
    }
    if (letter >= 'A' && letter <= 'F') {
        return letter - 'A' + 10;
    }
    return -1;
}

/// Call to make a letter of the game's names small.
///
/// @param letter  It, or any other sign: that stays as it is.
/// @return It, small.
[[nodiscard]] static inline uint16_t wsmod_small_letter(const uint16_t letter) {
    return letter >= 'A' && letter <= 'Z' ? (uint16_t)(letter + ('a' - 'A')) : letter;
}

#endif
