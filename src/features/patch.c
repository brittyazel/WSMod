// patch.c - applying byte patches
//
// Applies manifest patches, refusing any whose current bytes do not match what the manifest
// expects, so a different game build is left untouched.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "patch.h"

#include "../platform/game_image.h"
#include "../platform/log.h"
#include "../platform/memory.h"

#include <stdio.h>

// format_bytes: writes bytes as "48 89 5C " for the log (cut off if `out` is too small).
static void format_bytes(const uint8_t* bytes, size_t length, char* out, size_t size) {
    size_t used = 0;
    out[0] = '\0';
    for (size_t i = 0; i < length && used + 4 < size; i++) {
        used += (size_t)snprintf(out + used, size - used, "%02X ", bytes[i]);
    }
}

// wsmod_patch_apply: applies one patch only if it is safe. Already written: nothing to do. Current
// bytes equal `expect` (wildcards allowed): write. Anything else means a different game build, so
// the patch is refused and the bytes found are logged.
WsmodPatchResult wsmod_patch_apply(const WsmodPatch* patch) {
    if (!patch->enabled) {
        return WSMOD_PATCH_DISABLED;
    }

    // 1. the target range must lie inside the game image

    size_t length = patch->write.len;
    uint8_t* target = wsmod_game_image_rva_to_ptr(patch->rva, length);
    if (!target) {
        return WSMOD_PATCH_BAD_ADDRESS;
    }

    // 2. already patched (e.g. applied twice): nothing to do
    if (wsmod_byte_pattern_match(&patch->write, target)) {
        return WSMOD_PATCH_ALREADY_APPLIED;
    }

    // 3. the safety check: only touch bytes that are exactly what the manifest was written against
    if (!wsmod_byte_pattern_match(&patch->expect, target)) {
        char actual[3 * WSMOD_MAX_PATTERN_BYTES + 1];
        format_bytes(target, length, actual, sizeof actual);
        wsmod_log("patch '%s': found %s", patch->name, actual);
        return WSMOD_PATCH_MISMATCH;
    }

    // 4. all checks passed: write
    return wsmod_memory_write_code(target, patch->write.bytes, length)
               ? WSMOD_PATCH_APPLIED
               : WSMOD_PATCH_WRITE_FAILED;
}

// wsmod_patch_result_name: log text for a patch result.
const char* wsmod_patch_result_name(WsmodPatchResult result) {
    switch (result) {
    case WSMOD_PATCH_APPLIED: return "applied";
    case WSMOD_PATCH_ALREADY_APPLIED: return "already applied";
    case WSMOD_PATCH_DISABLED: return "disabled";
    case WSMOD_PATCH_MISMATCH: return "SKIPPED: bytes do not match 'expect'";
    case WSMOD_PATCH_BAD_ADDRESS: return "SKIPPED: address outside the image";
    case WSMOD_PATCH_WRITE_FAILED: return "FAILED: could not write memory";
    }
    return "unknown";
}

// wsmod_patch_apply_all: applies every patch in the manifest, logging one line each.
// Returns how many were actually written.
size_t wsmod_patch_apply_all(const WsmodManifest* manifest) {
    size_t applied = 0;
    for (size_t i = 0; i < manifest->count; i++) {
        const WsmodPatch* patch = &manifest->patches[i];
        WsmodPatchResult result = wsmod_patch_apply(patch);
        wsmod_log("patch '%s' (rva 0x%X): %s", patch->name, patch->rva, wsmod_patch_result_name(result));
        if (result == WSMOD_PATCH_APPLIED) {
            applied++;
        }
    }
    return applied;
}
