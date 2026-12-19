// patch.c - applying byte patches
//
// Applies manifest patches, refusing any whose current bytes do not match what the manifest
// expects, so a different game build is left untouched.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "patch.h"

#include "../platform/files.h"
#include "../platform/game/image.h"
#include "../platform/log.h"
#include "../platform/memory.h"

#include <stdio.h>
#include <stdlib.h>

/// Formats bytes as "48 89 5C " for the log.
///
/// @param bytes   The bytes to format.
/// @param length  How many bytes.
/// @param out     Receives the text, cut off if it is too small.
/// @param size    Size of `out`, in bytes.
static void format_bytes(const uint8_t* bytes, const size_t length, char* out, const size_t size) {
    size_t used = 0;
    out[0] = '\0';
    for (size_t i = 0; i < length && used + 4 < size; i++) {
        used += (size_t)snprintf(out + used, size - used, "%02X ", bytes[i]);
    }
}

/// Compares the bytes in memory with `write` and `expect`, and writes only when that is safe; otherwise
/// refuses and logs the bytes it found.
WSModPatchResult wsmod_patch_apply(const WSModPatch* patch) {
    if (!patch->enabled) {
        return WSMOD_PATCH_DISABLED;
    }

    // 1. the target range must lie inside the game image

    const size_t length = patch->write.len;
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

/// Maps each result to a short fixed string.
const char* wsmod_patch_result_name(const WSModPatchResult result) {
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

/// Applies each patch in order and counts the ones actually written.
size_t wsmod_patch_apply_all(const WSModManifest* manifest) {
    size_t applied = 0;
    for (size_t i = 0; i < manifest->count; i++) {
        const WSModPatch* patch = &manifest->patches[i];
        const WSModPatchResult result = wsmod_patch_apply(patch);
        wsmod_log("patch '%s' (rva 0x%X): %s", patch->name, patch->rva, wsmod_patch_result_name(result));
        if (result == WSMOD_PATCH_APPLIED) {
            applied++;
        }
    }
    return applied;
}

/// Reads and parses the file, then applies it; each failure is logged and applies nothing.
void wsmod_patch_apply_file(const char* relative_path) {
    char path[WSMOD_MAX_PATH];
    static WSModManifest manifest; // large: keep off the stack
    char error[256];

    if (!wsmod_files_install_path(relative_path, path, sizeof path)) {
        return;
    }

    char* text = wsmod_files_read_text(path);
    if (!text) {
        wsmod_log("patches: no readable %s, skipped", path);
        return;
    }

    if (!wsmod_manifest_parse(text, &manifest, error, sizeof error)) {
        wsmod_log("patches: manifest rejected, nothing applied (%s)", error);
    }
    else {
        const size_t applied = wsmod_patch_apply_all(&manifest);
        wsmod_log("patches: %zu of %zu applied", applied, manifest.count);
    }
    free(text);
}
