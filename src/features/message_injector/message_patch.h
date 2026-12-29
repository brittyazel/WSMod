// message_patch - byte edits for a captured message
//
// A patch is a short list of "offset=bytes" edits, such as `0x10=2a000000, 0x20=01`, that change a copy of a message
// before it is delivered to the game. Pure text and byte handling, so it is tested on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_MESSAGE_PATCH_H
#define WSMOD_MESSAGE_PATCH_H

#include <stddef.h>
#include <stdint.h>

/// How many edits one patch can hold.
constexpr size_t WSMOD_PATCH_MAX_EDITS = 16;
/// How many bytes one edit can write.
constexpr size_t WSMOD_PATCH_MAX_EDIT_BYTES = 16;

/// One edit: write `length` bytes at `offset`.
typedef struct WSModPatchEdit {
    uint32_t offset;
    uint8_t length;
    uint8_t bytes[WSMOD_PATCH_MAX_EDIT_BYTES];
} WSModPatchEdit;

/// A parsed patch.
typedef struct WSModMessagePatch {
    size_t count;
    WSModPatchEdit edits[WSMOD_PATCH_MAX_EDITS];
} WSModMessagePatch;

/// Call to read a patch from settings text. Edits are separated by commas; each is an offset (decimal or 0x hex),
/// an equals sign, and whole bytes as hex digits. Empty text is a patch with no edits.
///
/// @param text      NUL-terminated text, such as `0x10=2a000000, 0x20=01`.
/// @param out       Receives the patch.
/// @param err       Receives a one-line message on failure.
/// @param err_size  Size of `err`, in bytes.
/// @return False if the text has a mistake; `out` is then not to be used.
[[nodiscard]] bool wsmod_message_patch_parse(const char* text, WSModMessagePatch* out, char* err, size_t err_size);

/// Call to write the edits into a copy of a message.
///
/// @param patch   The patch.
/// @param buffer  The bytes to change.
/// @param size    Size of `buffer`, in bytes.
/// @return False if an edit would write past the end; `buffer` is then unchanged.
[[nodiscard]] bool wsmod_message_patch_apply(const WSModMessagePatch* patch, uint8_t* buffer, size_t size);

#endif
