// hdr_swap_chain.c - see hdr_swap_chain.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "hdr_swap_chain.h"

#include "hdr_sizes.h"

#include "../../platform/com.h"

#include <dxgi1_6.h>

#include <stddef.h>

/// The three ways. Windows gets light in 16-bit float, as Microsoft recommends: in HDR10 the game was dull and washed
/// out on one monitor whenever it filled the screen and was in front, as Windows then hands frames on without putting
/// the screen together (2027-01-01, native and DXVK).
static const struct {
    const char* name;
    DXGI_FORMAT format;
    DXGI_COLOR_SPACE_TYPE space;
} WAYS[WSMOD_SHOWN_WAYS] = {
        [WSMOD_SHOWN_SDR] = {
            .name = "without HDR", .format = DXGI_FORMAT_R10G10B10A2_UNORM,
            .space = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709,
        },
        [WSMOD_SHOWN_HDR10] = {
            .name = "HDR10", .format = DXGI_FORMAT_R10G10B10A2_UNORM,
            .space = DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020,
        },
        [WSMOD_SHOWN_SCRGB] = {
            .name = "16-bit float", .format = DXGI_FORMAT_R16G16B16A16_FLOAT,
            .space = DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709,
        },
    };

/// From the table.
const char* wsmod_hdr_way_name(const uint32_t way) {
    return WAYS[way].name;
}

/// One of the table's.
bool wsmod_hdr_format_is_ours(const DXGI_FORMAT format) {
    for (size_t i = 0; i < WSMOD_SHOWN_WAYS; i++) {
        if (WAYS[i].format == format) {
            return true;
        }
    }
    return false;
}

/// Only if it has another.
HRESULT wsmod_hdr_swap_chain_fit(IDXGISwapChain* swap_chain, const uint32_t way) {
    DXGI_SWAP_CHAIN_DESC desc;
    const HRESULT hr = IDXGISwapChain_GetDesc(swap_chain, &desc);
    if (FAILED(hr) || desc.BufferDesc.Format == WAYS[way].format) {
        return hr;
    }
    return IDXGISwapChain_ResizeBuffers(swap_chain, 0, desc.BufferDesc.Width, desc.BufferDesc.Height, WAYS[way].format,
                                        desc.Flags);
}

/// Tells a Linux desktop how bright frames can be, so that it need not hold them down further. Not Windows: Microsoft
/// advises against it, as monitors do with it what they like. Frames go no higher than the monitor says it can anyway.
///
/// @param swap_chain  The swap chain.
/// @param look        How frames are shown.
static void tell_linux_brightest(IDXGISwapChain4* swap_chain, const WSModHdrLook* look) {
    if (look->way == WSMOD_SHOWN_SDR) {
        (void)IDXGISwapChain4_SetHDRMetaData(swap_chain, DXGI_HDR_METADATA_TYPE_NONE, 0, nullptr);
        return;
    }
    const float peak_nits = look->white_nits * (look->room + 1.0f);
    DXGI_HDR_METADATA_HDR10 about = {
            // BT.709's colors and D65's white, in steps of 0.00002
            .RedPrimary = {32000, 16500}, .GreenPrimary = {15000, 30000}, .BluePrimary = {7500, 3000},
            .WhitePoint = {15635, 16450}, .MaxMasteringLuminance = (UINT)peak_nits, .MinMasteringLuminance = 1,
            .MaxContentLightLevel = (UINT16)peak_nits, .MaxFrameAverageLightLevel = 0,
        };
    (void)IDXGISwapChain4_SetHDRMetaData(swap_chain, DXGI_HDR_METADATA_TYPE_HDR10, sizeof about, &about);
}

/// Has the swap chain take a way's color space.
///
/// @param swap_chain  The swap chain, with the way's format.
/// @param look        How frames are shown.
/// @param wine        The system is Wine.
/// @return False if it cannot.
static bool set_space(IDXGISwapChain* swap_chain, const WSModHdrLook* look, const bool wine) {
    const DXGI_COLOR_SPACE_TYPE space = WAYS[look->way].space;
    IDXGISwapChain4* newer = nullptr;
    if (FAILED(IDXGISwapChain_QueryInterface(swap_chain, &WSMOD_IID_DXGI_SWAP_CHAIN4, (void**)&newer))) {
        return false; // before Windows 10 1703
    }
    UINT support = 0;
    const bool set = SUCCEEDED(IDXGISwapChain4_CheckColorSpaceSupport(newer, space, &support)) &&
        (support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT) != 0 &&
        SUCCEEDED(IDXGISwapChain4_SetColorSpace1(newer, space));
    if (set && wine) {
        tell_linux_brightest(newer, look);
    }
    WSMOD_RELEASE(newer);
    return set;
}

/// Without HDR the format is enough: the color space is the one a swap chain has from the start, which an old Windows
/// cannot be told.
bool wsmod_hdr_swap_chain_use(IDXGISwapChain* swap_chain, const WSModHdrLook* look, const bool wine) {
    if (FAILED(wsmod_hdr_swap_chain_fit(swap_chain, look->way))) {
        return false;
    }
    return set_space(swap_chain, look, wine) || look->way == WSMOD_SHOWN_SDR;
}
