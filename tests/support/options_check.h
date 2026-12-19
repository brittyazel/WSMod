// options_check.h - the checks every feature's options get, shared by each feature's test_options.c
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TESTS_OPTIONS_CHECK_H
#define WSMOD_TESTS_OPTIONS_CHECK_H

#include "utils/ini.h"

#include <stddef.h>

/// A feature's options reader, taking its options struct as void*.
typedef bool (*OptionsRead)(const WSModIniSection* section, void* out, char* err, size_t err_size);

/// Defines `name`, an OptionsRead that calls `read` with a `type`.
#define OPTIONS_READER(name, type, read) \
    static bool name(const WSModIniSection* section, void* out, char* err, size_t err_size) { \
        return read(section, (type*)out, err, err_size); \
    }

/// Parses "[name]\n" + `body` and reads the section with `read` into `out`. A document that does not parse is a test
/// failure (printed and counted).
///
/// @param name      The section's name.
/// @param body      The section's lines, each ending in "\n".
/// @param read      The feature's options reader.
/// @param out       Receives the options.
/// @param err       Receives the reader's message when it refuses the section.
/// @param err_size  Size of `err`.
/// @return Whether the section parsed and was accepted.
bool read_options(const char* name, const char* body, OptionsRead read, void* out, char* err, size_t err_size);

/// The checks every feature's options get: each key is shown in the default text (unless `text_sets_values`), every
/// "key =" line there is a key and none is commented out, an empty section is accepted, and the default text is
/// accepted and reads back as the defaults (unless `text_sets_values`: url_mapper's rules). Each failure is printed
/// and counted.
///
/// @param name              The section's name.
/// @param keys              The feature's keys, ending with a nullptr.
/// @param text              The default text: the settings.ini text, followed by the diagnostics.ini text if any.
/// @param read              The feature's options reader.
/// @param size              Size of the feature's options struct; at most 16384.
/// @param text_sets_values  True if the default text sets values instead of showing the defaults.
void check_options(const char* name, const char* const* keys, const char* text, OptionsRead read, size_t size,
                   bool text_sets_values);

/// The check a feature with debugging keys gets: its settings.ini text shows none of them (no `debug_*` key), and its
/// diagnostics.ini text shows only those. Each key in the wrong text is printed and counted as a failure. Pass both
/// texts joined to check_options.
///
/// @param name              The section's name.
/// @param settings_text     The feature's settings.ini text.
/// @param diagnostics_text  The feature's diagnostics.ini text.
void check_split(const char* name, const char* settings_text, const char* diagnostics_text);

/// Whether `body` in [name] is refused with a message that contains `reason`; if not, a test failure (printed and
/// counted).
///
/// @param name    The section's name.
/// @param read    The feature's options reader.
/// @param body    The section's lines, each ending in "\n".
/// @param reason  Text the refusal's message must contain.
/// @return True if it was refused with that message.
bool rejects(const char* name, OptionsRead read, const char* body, const char* reason);

#endif
