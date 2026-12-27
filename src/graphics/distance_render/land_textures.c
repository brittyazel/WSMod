// land_textures.c - see land_textures.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "land_textures.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/log.h"

static ID3D11DeviceContext* g_context;
static ID3D11Texture2D* g_textures[WSMOD_GROUND_TEXTURES];
static ID3D11ShaderResourceView* g_views[WSMOD_GROUND_TEXTURES];

/// Puts one size of a square's picture into its texture.
///
/// @param which    The texture.
/// @param size     Which size.
/// @param place    The square's place.
/// @param side     The picture's width and height at that size.
/// @param bytes    It.
/// @param stride   How many bytes a row is; of a packed one, a row of blocks.
static void put_picture(const WSModGroundTexture which, const UINT size, const size_t place, const size_t side,
                        const void* bytes, const size_t stride) {
    const UINT left = (UINT)(place % WSMOD_SQUARES_ACROSS * side);
    const UINT top = (UINT)(place / WSMOD_SQUARES_ACROSS * side);
    const D3D11_BOX box = {
            .left = left, .top = top, .front = 0, .right = left + (UINT)side, .bottom = top + (UINT)side, .back = 1,
        };
    ID3D11DeviceContext_UpdateSubresource(g_context, (ID3D11Resource*)g_textures[which], size, &box, bytes,
                                          (UINT)stride, 0);
}

/// Puts a square's cells into their texture.
///
/// @param place  Its place.
/// @param cells  The cells.
static void put_cells(const size_t place, const WSModCells* cells) {
    put_picture(WSMOD_GROUND_CELLS, 0, place, WSMOD_LAND_CELLS, cells->slots,
                (size_t)WSMOD_LAND_CELLS * WSMOD_CELL_LAYERS);
}

/// Puts all sizes of a square's heights.
///
/// @param place    Its place.
/// @param heights  They, the full size first.
static void put_heights(const size_t place, const uint16_t* heights) {
    for (UINT size = 0; size < WSMOD_HEIGHT_SIZES; size++) {
        const size_t side = (size_t)WSMOD_LAND_HEIGHTS >> size;
        put_picture(WSMOD_GROUND_HEIGHTS, size, place, side, heights, side * sizeof *heights);
        heights += side * side;
    }
}

/// Puts all sizes of a picture that is packed as BC1.
///
/// @param which  The texture.
/// @param sizes  How many sizes.
/// @param place  The square's place.
/// @param bytes  They, the full one first.
static void put_packed(const WSModGroundTexture which, const UINT sizes, const size_t place, const uint8_t* bytes) {
    for (UINT size = 0; size < sizes; size++) {
        const size_t side = (size_t)WSMOD_LAND_PIXELS >> size;
        put_picture(which, size, place, side, bytes, side * 2);
        bytes += side * side / 2;
    }
}

/// The cells last: with them it is seen.
void wsmod_land_textures_put_square(const size_t place, const WSModSquarePictures* pictures, const WSModCells* cells) {
    put_heights(place, pictures->heights);
    put_packed(WSMOD_GROUND_SHARES, WSMOD_SHARE_SIZES, place, pictures->shares);
    put_packed(WSMOD_GROUND_TINT, WSMOD_TINT_SIZES, place, pictures->tint);
    put_cells(place, cells);
}

/// Cells of no ground textures, and flat: hills left behind from another map, though nothing is drawn of them, hid what
/// lies behind them, the sea for one.
void wsmod_land_textures_clear_square(const size_t place) {
    static const WSModCells none;
    static uint16_t flat[WSMOD_ALL_SIZES(WSMOD_LAND_HEIGHTS)]; // 170 KB
    if (flat[0] == 0) {
        for (size_t i = 0; i < sizeof flat / sizeof flat[0]; i++) {
            flat[i] = WSMOD_LAND_FLAT;
        }
    }
    put_cells(place, &none);
    put_heights(place, flat);
}

/// All its sizes.
void wsmod_land_textures_put_layer(const size_t slot, const WSModLayerPictures* pictures) {
    const uint8_t* pixels = pictures->pixels[0];
    for (UINT size = 0; size < WSMOD_LAYER_SIZES; size++) {
        const UINT side = (UINT)WSMOD_GROUND_LAYER_SIDE >> size;
        ID3D11DeviceContext_UpdateSubresource(g_context, (ID3D11Resource*)g_textures[WSMOD_GROUND_LAYERS],
                                              (UINT)slot * WSMOD_LAYER_SIZES + size, nullptr, pixels, side * 4, 0);
        pixels += (size_t)side * side * 4;
    }
}

/// What a texture is like.
typedef struct {
    UINT side;
    UINT sizes;
    UINT count; ///< How many there are in an array.
    DXGI_FORMAT format;
} TextureKind;

/// All of them, then no ground in any place.
bool wsmod_land_textures_make(ID3D11DeviceContext* context) {
    static constexpr TextureKind KINDS[WSMOD_GROUND_TEXTURES] = {
            [WSMOD_GROUND_HEIGHTS] = {
                .side = WSMOD_SQUARES_ACROSS * WSMOD_LAND_HEIGHTS, .sizes = WSMOD_HEIGHT_SIZES, .count = 1,
                .format = DXGI_FORMAT_R16_UNORM,
            },
            [WSMOD_GROUND_CELLS] = {
                .side = WSMOD_SQUARES_ACROSS * WSMOD_LAND_CELLS, .sizes = 1, .count = 1,
                .format = DXGI_FORMAT_R8G8B8A8_UINT,
            },
            [WSMOD_GROUND_SHARES] = {
                .side = WSMOD_SQUARES_ACROSS * WSMOD_LAND_PIXELS, .sizes = WSMOD_SHARE_SIZES, .count = 1,
                .format = DXGI_FORMAT_BC1_UNORM,
            },
            [WSMOD_GROUND_TINT] = {
                .side = WSMOD_SQUARES_ACROSS * WSMOD_LAND_PIXELS, .sizes = WSMOD_TINT_SIZES, .count = 1,
                .format = DXGI_FORMAT_BC1_UNORM,
            },
            [WSMOD_GROUND_LAYERS] = {
                .side = WSMOD_GROUND_LAYER_SIDE, .sizes = WSMOD_LAYER_SIZES, .count = WSMOD_LAYER_SLOTS,
                .format = DXGI_FORMAT_R8G8B8A8_UNORM,
            },
        };
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext_GetDevice(context, &device);
    HRESULT hr = S_OK;
    for (size_t i = 0; i < WSMOD_GROUND_TEXTURES && SUCCEEDED(hr); i++) {
        const D3D11_TEXTURE2D_DESC desc = {
                .Width = KINDS[i].side, .Height = KINDS[i].side, .MipLevels = KINDS[i].sizes,
                .ArraySize = KINDS[i].count, .Format = KINDS[i].format, .SampleDesc = {.Count = 1},
                .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
            };
        hr = wsmod_d3d11_create_texture_2d(device, &desc, nullptr, &g_textures[i]);
        if (SUCCEEDED(hr)) {
            hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)g_textures[i], nullptr, &g_views[i]);
        }
    }
    WSMOD_RELEASE(device);
    if (FAILED(hr)) {
        wsmod_log("distance_render: could not make the textures of the land (0x%08lx): the far land stays the game's",
                  (unsigned long)hr);
        return false;
    }
    g_context = context;
    for (size_t place = 0; place < WSMOD_SQUARES; place++) {
        wsmod_land_textures_clear_square(place);
    }
    return true;
}

/// Made with them.
ID3D11ShaderResourceView* const* wsmod_land_textures_views() {
    return g_views;
}
