// blob_texture.c - the clear texels, and when they are given (see blob_texture.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "blob_texture.h"

#include "blob_draws.h"
#include "blob_shadow.h"
#include "shadow_log.h"

#include "../../platform/log.h"

#include <stdatomic.h>

/// The rows of the largest level are enough for every level: all of them are 0.
static const unsigned char CLEAR_TEXELS[WSMOD_BLOB_SHADOW_SIZE * WSMOD_BLOB_SHADOW_SIZE * 4];

/// One level's data: rows of CLEAR_TEXELS.
///
/// @param level  The mip level.
#define CLEAR_LEVEL(level) \
    {.pSysMem = CLEAR_TEXELS, .SysMemPitch = (WSMOD_BLOB_SHADOW_SIZE >> (level)) * 4}
static const D3D11_SUBRESOURCE_DATA CLEAR_LEVELS[] = {
        CLEAR_LEVEL(0), CLEAR_LEVEL(1), CLEAR_LEVEL(2), CLEAR_LEVEL(3),
        CLEAR_LEVEL(4), CLEAR_LEVEL(5), CLEAR_LEVEL(6), CLEAR_LEVEL(7),
    };
static_assert(sizeof CLEAR_LEVELS / sizeof CLEAR_LEVELS[0] == WSMOD_BLOB_SHADOW_MIPS, "one for each level");

static atomic_uint g_hidden; ///< Blob textures made clear.
static atomic_uint g_lookalikes; ///< With debug_log_shadow: 128x128 textures that were not it, logged.

/// Whether a format has four bytes a texel (the RGBA8 and BGRA8 kinds), as the blob shadow's does.
///
/// @param format  The texture's format.
/// @return True for those formats.
static bool four_bytes(const DXGI_FORMAT format) {
    return format == DXGI_FORMAT_R8G8B8A8_TYPELESS || format == DXGI_FORMAT_R8G8B8A8_UNORM ||
        format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || format == DXGI_FORMAT_B8G8R8A8_TYPELESS ||
        format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
}

/// Its size, format and pixels are checked; then the blobs' draws are left out.
const D3D11_SUBRESOURCE_DATA* wsmod_blob_texture_making(const D3D11_TEXTURE2D_DESC* desc,
                                                        const D3D11_SUBRESOURCE_DATA* initial) {
    if (!initial || desc->Width != WSMOD_BLOB_SHADOW_SIZE || desc->Height != WSMOD_BLOB_SHADOW_SIZE ||
        desc->ArraySize != 1 || desc->MipLevels > WSMOD_BLOB_SHADOW_MIPS || !four_bytes(desc->Format)) {
        return nullptr;
    }
    if (!wsmod_blob_shadow_is(desc->Width, desc->Height, initial[0].pSysMem, initial[0].SysMemPitch)) {
        if (wsmod_shadow_log_on() && atomic_fetch_add(&g_lookalikes, 1) < 8) {
            wsmod_log("shadows: a 128x128 texture (format %u, %u mip levels) that is not the blob shadow: hash 0x%08x",
                      (unsigned)desc->Format, desc->MipLevels,
                      initial[0].pSysMem && initial[0].SysMemPitch >= 512
                          ? wsmod_blob_shadow_hash(initial[0].pSysMem, 512, 128, initial[0].SysMemPitch)
                          : 0u);
        }
        return nullptr;
    }
    if (atomic_fetch_add(&g_hidden, 1) == 0) {
        wsmod_log("shadows: the game made its blob shadow texture (format %u); it is made clear, so characters keep "
                  "only their real shadow", (unsigned)desc->Format);
    }
    wsmod_blob_draws_set_clear(true);
    return CLEAR_LEVELS;
}
