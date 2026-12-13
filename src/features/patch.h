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

/// Applies one patch if the current bytes are what the manifest expects; otherwise refuses.
///
/// @param patch  The patch to apply.
/// @return What happened.
[[nodiscard]] WSModPatchResult wsmod_patch_apply(const WSModPatch* patch);

/// Short text for a result, for the log.
///
/// @param result  A result from wsmod_patch_apply.
/// @return A static string; never NULL.
[[nodiscard]] const char* wsmod_patch_result_name(WSModPatchResult result);

/// Applies every patch of the manifest, logging one line each.
///
/// @param manifest  The parsed manifest.
/// @return How many patches were actually written (not counting already-applied ones).
[[nodiscard]] size_t wsmod_patch_apply_all(const WSModManifest* manifest);

#endif
