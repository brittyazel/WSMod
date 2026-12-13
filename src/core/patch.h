/*
 * patch.h - applying byte patches
 *
 * Applies one manifest byte patch, but only if the bytes in memory are what the manifest expects;
 * otherwise it is refused and the game is left untouched.
 *
 * SPDX-License-Identifier: MIT
 * Part of WildStar-Mod-Loader. See the LICENSE file in the repository root.
 */

#ifndef WSMOD_PATCH_H
#define WSMOD_PATCH_H

#include "manifest.h"

typedef enum {
    WSMOD_PATCH_APPLIED,
    WSMOD_PATCH_ALREADY_APPLIED, /* bytes already equal 'write' */
    WSMOD_PATCH_DISABLED,
    WSMOD_PATCH_MISMATCH,        /* bytes are neither 'expect' nor 'write': wrong build, left untouched */
    WSMOD_PATCH_BAD_ADDRESS,     /* RVA outside the image */
    WSMOD_PATCH_WRITE_FAILED
} WsmodPatchResult;

/* Applies one patch if the current bytes are what the manifest expects; otherwise refuses. */
WsmodPatchResult wsmod_patch_apply(const WsmodPatch *patch);

/* Short text for a result, for the log. */
const char *wsmod_patch_result_name(WsmodPatchResult result);

/* Applies every patch of the manifest, logging one line each. Returns how many were applied. */
size_t wsmod_patch_apply_all(const WsmodManifest *manifest);

#endif
