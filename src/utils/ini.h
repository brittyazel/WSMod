// ini - a small reader for "[section] key = value" text. Pure C (host-testable).
//
// Parses a whole document once, then answers lookups by section and key. A "#" or ";" starts a comment and
// blank lines are ignored. Every setting must sit under a [section]; a key given twice in one section is
// an error. A mistake rejects the whole document with a one-line reason that names the line.
//
//     # a comment
//     [custom_server]
//     server = bezgelor.com
//     enabled = yes
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_INI_H
#define WSMOD_INI_H

#include <stddef.h>
#include <stdint.h>

/// The text of a number given as a macro, for a feature's default settings text, so the text and the value can
/// never differ: with `#define WSMOD_X_DEFAULT_SIZE 256`, `"# size = " WSMOD_INI_TEXT(WSMOD_X_DEFAULT_SIZE) "\n"`
/// is "# size = 256\n". The macro must be a plain number (no suffix such as u).
#define WSMOD_INI_TEXT(value) WSMOD_INI_TEXT_(value)
/// The step of WSMOD_INI_TEXT that makes the macro given to it expand before it is turned into text.
#define WSMOD_INI_TEXT_(value) #value

/// How many settings one document can hold.
constexpr int WSMOD_INI_MAX_ENTRIES = 128;

/// One "key = value" line. The strings point into the document's own copy of the text.
typedef struct {
    const char* section; ///< The [section] it is under.
    const char* key;
    const char* value;
    unsigned line; ///< Its line number in the text, from 1.
} WSModIniEntry;

/// A parsed document. Free it with wsmod_ini_free.
typedef struct {
    char* text; ///< The document's own copy of the text, which the entries point into.
    const char* name;
    ///< The file it came from, named in messages ("diagnostics.ini line 4"); nullptr after
                         ///< parsing, set it if you like.
    size_t count; ///< How many entries are in use.
    WSModIniEntry entries[WSMOD_INI_MAX_ENTRIES];
} WSModIni;

/// Call to parse text into a document. On success the caller owns the result and frees it with wsmod_ini_free;
/// on failure there is nothing to free.
///
/// @param text      NUL-terminated text.
/// @param out       Receives the document.
/// @param err       Receives a one-line message such as "line 3: expected key = value" on failure.
/// @param err_size  Size of `err`, in bytes.
/// @return False if the text has a mistake.
[[nodiscard]] bool wsmod_ini_parse(const char* text, WSModIni* out, char* err, size_t err_size);

/// Call to release a document from wsmod_ini_parse. Calling it twice, or on a document that failed to parse, is
/// harmless.
///
/// @param ini  The document.
void wsmod_ini_free(WSModIni* ini);

/// Call to find the first setting whose section is not one of the sections you know, to catch typos.
///
/// @param ini      The document.
/// @param names    The section names that are allowed, ending with a nullptr.
/// @param line     Receives the offending line number, if there is one. May be nullptr.
/// @return The unknown section's name, or nullptr if every setting belongs to a known section.
[[nodiscard]] const char* wsmod_ini_unknown_section(const WSModIni* ini, const char* const* names, unsigned* line);

/// One section of a document, as handed to a feature. `ini` is nullptr when the settings file could not be used (it
/// exists but is unreadable or has a mistake): lookups then find nothing, and wsmod_ini_section_usable says so.
typedef struct {
    const WSModIni* ini; ///< The document, or nullptr if the settings are unusable.
    const char* name; ///< The section's name.
    const WSModIni* first; ///< A document looked in before `ini`, whose keys win (diagnostics.ini), or nullptr.
} WSModIniSection;

/// Call to tell a missing key from a settings file that could not be used at all.
///
/// @param section  The section.
/// @return False if the document behind it could not be read or parsed.
[[nodiscard]] bool wsmod_ini_section_usable(const WSModIniSection* section);

/// Call to read a value from a section.
///
/// @param section  The section.
/// @param key      The key.
/// @param line     Receives the value's line number if it is set. May be nullptr.
/// @return The value, which lives as long as the document, or nullptr if the key is not set.
[[nodiscard]] const char* wsmod_ini_section_get(const WSModIniSection* section, const char* key, unsigned* line);

/// Call to name where a key's value was found, for a message about it: "line 4", or "diagnostics.ini line 4" when
/// the document it is in has a name (WSModIni.name).
///
/// @param section   The section.
/// @param key       The key.
/// @param out       Receives the text.
/// @param out_size  Size of `out`, in bytes.
void wsmod_ini_section_where(const WSModIniSection* section, const char* key, char* out, size_t out_size);

/// Call to read a yes/no value: yes, true or 1 for true; no, false or 0 for false (any letter case). If the key is
/// not set, `value` is left as you passed it, so set your default first.
///
/// @param section   The section.
/// @param key       The key.
/// @param value     Receives the value if the key is set.
/// @param err       Receives a one-line message such as "line 4: enabled: expected yes or no: maybe" on failure.
/// @param err_size  Size of `err`, in bytes.
/// @return False if the key is set to something that is not yes or no.
[[nodiscard]] bool wsmod_ini_section_flag(const WSModIniSection* section, const char* key, bool* value, char* err,
                                          size_t err_size);

/// Call to read a whole number within a range. If the key is not set, `value` is left as you passed it, so set your
/// default first.
///
/// @param section   The section.
/// @param key       The key.
/// @param minimum   Smallest accepted value.
/// @param maximum   Largest accepted value.
/// @param value     Receives the value if the key is set.
/// @param err       Receives a one-line message such as
///                  "line 4: timeout_ms: expected a number from 1000 to 600000: abc".
/// @param err_size  Size of `err`, in bytes.
/// @return False if the key is set to something that is not a whole number in range.
[[nodiscard]] bool wsmod_ini_section_uint(const WSModIniSection* section, const char* key, uint32_t minimum,
                                          uint32_t maximum, uint32_t* value, char* err, size_t err_size);

/// Call to read `auto` (any letter case) or a whole number within a range. If the key is not set, `automatic` and
/// `value` are left as you passed them, so set your defaults first.
///
/// @param section    The section.
/// @param key        The key.
/// @param minimum    Smallest accepted number.
/// @param maximum    Largest accepted number.
/// @param automatic  Receives true for auto, false for a number, if the key is set.
/// @param value      Receives the number, if the key is set to one.
/// @param err        Receives a one-line message such as "line 4: threads: expected auto or a number from 0 to 7: x".
/// @param err_size   Size of `err`, in bytes.
/// @return False if the key is set to something that is neither auto nor a whole number in range.
[[nodiscard]] bool wsmod_ini_section_uint_or_auto(const WSModIniSection* section, const char* key, uint32_t minimum,
                                                  uint32_t maximum, bool* automatic, uint32_t* value, char* err,
                                                  size_t err_size);

/// Call to find the first key in a section that you do not know, to catch typos. The key `enabled` is always
/// known: every feature has it. Only `section->ini` is looked in, not `section->first`.
///
/// @param section  The section.
/// @param known    The keys the feature understands, ending with a nullptr, or nullptr for none.
/// @param line     Receives the offending line number, if there is one. May be nullptr.
/// @return The unknown key, or nullptr if every key is known.
[[nodiscard]] const char* wsmod_ini_section_unknown_key(const WSModIniSection* section, const char* const* known,
                                                        unsigned* line);

#endif
