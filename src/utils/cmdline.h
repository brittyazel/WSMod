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

/// Call to tell whether a word is a switch, meaning it starts with '/' or '-', or with an en or em dash, as text copied
/// from a web page may have. The game takes the dashes only as 0x96 and 0x97 (Windows-1252), not as the Unicode
/// characters. A program name is not a switch.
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

/// Call to find the end of a word, which may have quoted parts anywhere: whitespace inside quotes belongs to it, and a
/// quote after an odd number of backslashes is an ordinary character.
///
/// @param word  The word's start.
/// @return The first character after it.
const wchar_t* wsmod_cmdline_word_end(const wchar_t* word);

/// Call to tell whether a word is a switch of the given name, without regard to letter case or to quotes around any of
/// it.
///
/// @param word  The word's start.
/// @param end   Its end.
/// @param name  The name in lower case, without the character that makes it a switch.
/// @return True if it is.
[[nodiscard]] bool wsmod_cmdline_is_switch_named(const wchar_t* word, const wchar_t* end, const wchar_t* name);

/// Call to find a switch by its name, without regard to letter case, and the word after it.
///
/// @param line    The command line.
/// @param name    The switch's name in lower case, without the character that makes it a switch.
/// @param begin   Receives the start of the word after it (without quotes around it). May be nullptr.
/// @param length  Receives that word's length; 0 if there is none. May be nullptr.
/// @return True if the switch is there.
bool wsmod_cmdline_find_switch(const wchar_t* line, const wchar_t* name, const wchar_t** begin, size_t* length);

/// Call before a command line is logged: copies it with the word after each switch that carries a secret (/password
/// and /authtoken, in any letter case) replaced by ***. That word is hidden whatever it is, as the game takes it.
///
/// @param line      The command line.
/// @param out       Receives the copy, cut short if it does not fit.
/// @param out_size  Size of `out`, in characters; at least 1.
void wsmod_cmdline_hide_secrets(const wchar_t* line, wchar_t* out, size_t out_size);

#endif
