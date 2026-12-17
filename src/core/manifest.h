// manifest - the byte-patch list (wsmod/patches.ini).
//
// Pure C so it can be unit-tested on the host. Format (one block per patch):
//
//     # comment (also ';')
//     [patch skip_intro_delay]
//     va     = 0x14034a3a0        # address as shown in the decompilation ...
//     rva    = 0x34a3a0           # ... or an offset from the image base (give exactly one)
//     expect = 48 89 5C 24 ?? 57  # bytes that must be there now; ?? = any byte
//     write  = 90 90 90 90 90 90  # replacement, same length, no ??
//     enabled = yes               # optional, default yes
//
// A manifest with any error is rejected as a whole (a half-applied patch set is
// worse than none); the error text names the offending line.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_MANIFEST_H
#define WSMOD_MANIFEST_H

#include "../utils/byte_pattern.h"

/// Most patches one manifest can hold.
constexpr int WSMOD_MAX_PATCHES = 256;
/// Longest patch name, including the terminator.
constexpr int WSMOD_MAX_NAME = 64;
/// Image base the decompilation addresses assume. The same macro as include/wsmod_api.h's, written identically so
/// a file may include both.
#define WSMOD_PREFERRED_BASE 0x140000000ull

/// One byte patch from the manifest.
typedef struct {
    char name[WSMOD_MAX_NAME]; ///< The patch's name, for the log.
    uint32_t rva; ///< Offset of the bytes from the image base.
    WSModBytePattern expect; ///< Bytes that must be there now (wildcards allowed).
    WSModBytePattern write; ///< Bytes to write (no wildcards).
    bool enabled; ///< False if the manifest switched the patch off.
} WSModPatch;

/// A parsed patches.ini.
typedef struct {
    WSModPatch patches[WSMOD_MAX_PATCHES]; ///< The patches, in file order.
    size_t count; ///< Number of patches in use.
} WSModManifest;

/// Call with the text of patches.ini to get the patches to apply. Any error rejects the whole manifest, with a
/// one-line reason in `err`.
///
/// @param text      NUL-terminated manifest text.
/// @param out       Receives the manifest.
/// @param err       Receives a one-line message if parsing fails.
/// @param err_size  Size of `err`, in bytes.
/// @return False if the manifest has any error.
[[nodiscard]] bool wsmod_manifest_parse(const char* text, WSModManifest* out, char* err, size_t err_size);

#endif
