// cmdline - reading a Windows command line
//
// Helpers for the parts of a command line the loader needs to look at: the first word, and whether a word is
// a switch. Pure C with no Windows API, so it builds and tests on the host. Lives in src/utils/.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CMDLINE_H
#define WSMOD_CMDLINE_H

#include <stddef.h>
#include <wchar.h>

/// Call to read the first word of a command line as CommandLineToArgvW reads argv[0]: "quoted" up to the closing
/// quote, otherwise up to whitespace. Leading whitespace is skipped.
///
/// @param cursor  The text to read from.
/// @param begin   Receives the start of the word's contents (without the quotes).
/// @param length  Receives the length of the word's contents.
/// @return The text after the word.
const wchar_t* wsmod_cmdline_first_word(const wchar_t* cursor, const wchar_t** begin, size_t* length);

/// Call to tell whether a word is a switch, meaning it starts with '/' or '-' (or an en or em dash, which the
/// game also accepts). A program name is not a switch.
///
/// @param word    Start of the word.
/// @param length  Length of the word.
/// @return True if it starts like a switch.
[[nodiscard]] bool wsmod_cmdline_is_switch(const wchar_t* word, size_t length);

/// Call to skip whitespace (spaces and tabs) at the start of a command line.
///
/// @param text  The text to read from.
/// @return The first character that is not whitespace.
const wchar_t* wsmod_cmdline_skip_space(const wchar_t* text);

#endif
