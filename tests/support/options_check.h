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

/// Parses "[name]\n" + `body` and reads the section with `read` into `out`. Returns whether the section was
/// accepted; a document that does not parse is a test failure.
bool read_options(const char* name, const char* body, OptionsRead read, void* out, char* err, size_t err_size);

/// The checks every feature's options get: each key shown in the default text and nothing else there, and the
/// default text reading back as the defaults (unless `text_sets_values`: url_mapper's rules).
void check_options(const char* name, const char* const* keys, const char* text, OptionsRead read, size_t size,
                   bool text_sets_values);

/// The check a feature with debugging keys gets: its settings.ini text shows none of them (no `debug_*` key), and its
/// diagnostics.ini text shows only those. Pass both texts joined to check_options.
void check_split(const char* name, const char* settings_text, const char* diagnostics_text);

/// Whether `body` in [name] is refused with a message that contains `reason`; if not, a test failure.
bool rejects(const char* name, OptionsRead read, const char* body, const char* reason);

#endif
