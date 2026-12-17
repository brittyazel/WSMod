// patch.h - applying byte patches
//
// Applies one manifest byte patch, but only if the bytes in memory are what the manifest expects;
// otherwise it is refused and the game is left untouched.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PATCH_H
#define WSMOD_PATCH_H

#include "manifest.h"

/// What happened when a patch was applied.
typedef enum {
    WSMOD_PATCH_APPLIED, ///< The bytes were written.
    WSMOD_PATCH_ALREADY_APPLIED, ///< The bytes already equal `write`.
    WSMOD_PATCH_DISABLED, ///< The manifest switched the patch off.
    WSMOD_PATCH_MISMATCH, ///< The bytes are neither `expect` nor `write`: wrong build, left untouched.
    WSMOD_PATCH_BAD_ADDRESS, ///< The RVA is outside the image.
    WSMOD_PATCH_WRITE_FAILED ///< The bytes could not be written.
} WSModPatchResult;

/// Call to apply one patch safely: it is written only if the game's current bytes are what the manifest
/// expects. Check the result to see what happened.
///
/// @param patch  The patch to apply.
/// @return What happened.
[[nodiscard]] WSModPatchResult wsmod_patch_apply(const WSModPatch* patch);

/// Call to turn a result into text for a log line.
///
/// @param result  A result from wsmod_patch_apply.
/// @return A static string; never nullptr.
[[nodiscard]] const char* wsmod_patch_result_name(WSModPatchResult result);

/// Call with a parsed manifest to apply all of its patches. Each result is logged.
///
/// @param manifest  The parsed manifest.
/// @return How many patches were actually written (not counting already-applied ones).
[[nodiscard]] size_t wsmod_patch_apply_all(const WSModManifest* manifest);

/// Call to apply a manifest file: read it, parse it and apply its patches. A missing or unreadable file is
/// skipped; a manifest with any error is rejected as a whole, so a half-applied patch set never happens.
/// Everything that happens is logged, and the game is never failed.
///
/// @param relative_path  Path of the manifest relative to the game folder, e.g. `wsmod\patches.ini`.
void wsmod_patch_apply_file(const char* relative_path);

#endif
