// options - the message_injector feature's settings: the [message_injector] section of wsmod/diagnostics.ini. Pure C
// (host-testable).
//
// The keys, their defaults and ranges, the text a new diagnostics.ini gets for the section, and reading the section.
// The defaults and ranges are macros so the text is built from them and cannot say something else.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_MESSAGE_INJECTOR_OPTIONS_H
#define WSMOD_MESSAGE_INJECTOR_OPTIONS_H

#include "message_patch.h"

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// The largest message number `id` accepts.
#define WSMOD_MESSAGE_INJECTOR_MAX_ID 0xfffff
/// `size` when it is not set, in bytes.
#define WSMOD_MESSAGE_INJECTOR_DEFAULT_SIZE 256
/// The smallest `size` accepted.
#define WSMOD_MESSAGE_INJECTOR_MIN_SIZE 16
/// The largest `size` accepted.
#define WSMOD_MESSAGE_INJECTOR_MAX_SIZE 4096
/// `delay_seconds` when it is not set.
#define WSMOD_MESSAGE_INJECTOR_DEFAULT_DELAY_SECONDS 5
/// The largest `delay_seconds` accepted (the smallest is 0).
#define WSMOD_MESSAGE_INJECTOR_MAX_DELAY_SECONDS 3600
/// `count` when it is not set.
#define WSMOD_MESSAGE_INJECTOR_DEFAULT_COUNT 1
/// The smallest `count` accepted.
#define WSMOD_MESSAGE_INJECTOR_MIN_COUNT 1
/// The largest `count` accepted.
#define WSMOD_MESSAGE_INJECTOR_MAX_COUNT 100

/// The keys of the [message_injector] section, ending with a nullptr.
extern const char* const WSMOD_MESSAGE_INJECTOR_KEYS[];

/// The settings read from the [message_injector] section.
typedef struct {
    uint32_t id; ///< The message number to capture; 0 if none (the feature then does nothing).
    uint32_t size; ///< How many bytes of the message to keep.
    bool deliver; ///< Hand the copy to the game.
    uint32_t delay_seconds; ///< Seconds after the capture before delivering.
    uint32_t count; ///< How many times to deliver it.
    WSModMessagePatch patch; ///< Edits to the copy before delivering.
} WSModMessageInjectorOptions;

/// The comment written above the [message_injector] line in a new diagnostics.ini.
#define WSMOD_MESSAGE_INJECTOR_DESCRIPTION \
    "# Off by default. A diagnostic for testing what the game does with a message: keeps a copy of the first\n" \
    "# message with the number `id` (its bytes go to wsmod.log) and, with deliver = yes, hands the game that copy\n" \
    "# again as if the server had sent it. Does nothing until `id` is set to a message number. A copy of a message\n" \
    "# that points at other data may crash the game: the log says which words look like pointers.\n"

/// The text of the [message_injector] section for a new diagnostics.ini, without the [message_injector] line. It reads
/// back as the defaults; a test checks that. (`id` = 0 is none.)
#define WSMOD_MESSAGE_INJECTOR_DEFAULT_SETTINGS \
    "# the message number to capture, e.g. 0x00c7; 0 = none, the feature does nothing\n" \
    "id = 0\n" \
    "# how many bytes of the message to keep (" WSMOD_INI_TEXT(WSMOD_MESSAGE_INJECTOR_MIN_SIZE) "-" \
    WSMOD_INI_TEXT(WSMOD_MESSAGE_INJECTOR_MAX_SIZE) ")\n" \
    "size = " WSMOD_INI_TEXT(WSMOD_MESSAGE_INJECTOR_DEFAULT_SIZE) "\n" \
    "# hand the copy to the game; no = only capture and log it\n" \
    "deliver = no\n" \
    "# seconds after the capture before delivering (0-" WSMOD_INI_TEXT(WSMOD_MESSAGE_INJECTOR_MAX_DELAY_SECONDS) ")\n" \
    "delay_seconds = " WSMOD_INI_TEXT(WSMOD_MESSAGE_INJECTOR_DEFAULT_DELAY_SECONDS) "\n" \
    "# how many times to deliver it (" WSMOD_INI_TEXT(WSMOD_MESSAGE_INJECTOR_MIN_COUNT) "-" \
    WSMOD_INI_TEXT(WSMOD_MESSAGE_INJECTOR_MAX_COUNT) ")\n" \
    "count = " WSMOD_INI_TEXT(WSMOD_MESSAGE_INJECTOR_DEFAULT_COUNT) "\n" \
    "# edits to the copy before delivering: offset=hexbytes, comma separated, e.g. 0x10=2a000000, 0x20=01\n" \
    "patch =\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults; `id` unset or 0 is none.
///
/// @param section   The [message_injector] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_message_injector_options_read(const WSModIniSection* section,
                                                       WSModMessageInjectorOptions* out, char* err, size_t err_size);

#endif
