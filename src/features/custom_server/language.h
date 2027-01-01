// language - the custom_server rule for a language whose files are not installed. Pure C (host-testable).
//
// The game reads its texts and voices from Patch\ClientData<EN, DE, FR, or ZH>, by the /lang on its command line: en
// for none and for one it does not know (FUN_14000ac90). If that one's files are missing it ends with an error
// (FUN_1401b4560), though those of another language are there: a French install has no English files. So a line that
// asks for what is missing is made to ask for what is there.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CUSTOM_SERVER_LANGUAGE_H
#define WSMOD_CUSTOM_SERVER_LANGUAGE_H

#include <stddef.h>
#include <wchar.h>

/// How many languages the game has files for.
constexpr size_t WSMOD_LANGUAGE_COUNT = 4;

/// The languages as /lang takes them and as their files are named (Windows does not mind the letter case). The first
/// is the game's own default; the others are in the order they are taken in when the one asked for is missing.
extern const char* const WSMOD_LANGUAGES[WSMOD_LANGUAGE_COUNT];

/// Call to get the language to start the game in, when that is not the one its command line asks for.
///
/// @param line       The game's command line.
/// @param installed  For each of WSMOD_LANGUAGES, whether its files are there.
/// @return The language to ask for instead; nullptr if the line is right as it is, or if no language is installed.
[[nodiscard]] const char* wsmod_language_instead(const wchar_t* line, const bool* installed);

/// Call to have a command line ask for another language: in its first /lang, which is the one the game takes, or in one
/// added at its end.
///
/// @param line       The command line.
/// @param language   One of WSMOD_LANGUAGES.
/// @param out        Receives the new line; not the same memory as `line`.
/// @param out_count  Room in `out`, in characters, including the terminator.
/// @return False if the result does not fit.
[[nodiscard]] bool wsmod_language_set(const wchar_t* line, const char* language, wchar_t* out, size_t out_count);

#endif
