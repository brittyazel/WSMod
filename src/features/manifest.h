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

constexpr int WSMOD_MAX_PATCHES = 256;
constexpr int WSMOD_MAX_NAME = 64;
constexpr unsigned long long WSMOD_PREFERRED_BASE = 0x140000000ull; // image base the decompilation addresses assume

typedef struct {
    char name[WSMOD_MAX_NAME];
    uint32_t rva;
    WsmodBytePattern expect;
    WsmodBytePattern write;
    bool enabled;
} WsmodPatch;

typedef struct {
    WsmodPatch patches[WSMOD_MAX_PATCHES];
    size_t count;
} WsmodManifest;

// Parses a NUL-terminated manifest text. On failure returns false and writes a
// one-line message to `err`.
[[nodiscard]] bool wsmod_manifest_parse(const char* text, WsmodManifest* out, char* err, size_t err_size);

#endif
