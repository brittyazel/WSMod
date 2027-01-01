// hdr_capture.c - see hdr_capture.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "hdr_capture.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/files.h"
#include "../../platform/log.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>

// an empty file of this name has the next frame's picture written into the other, once
#define CAPTURE_SWITCH_PATH "wsmod\\hdr_capture"
#define CAPTURE_PATH "wsmod\\hdr_picture.raw"

/// How often the picture is counted, in milliseconds.
static constexpr uint64_t COUNT_INTERVAL_MS = 5000;
/// The number a 16-bit float holds.
///
/// @param half  Its bits.
/// @return It; 0 for one below 0 or too small to matter.
static float number_of(const uint16_t half) {
    const int exponent = (half >> 10) & 31;
    if ((half & 0x8000) != 0 || exponent == 0) {
        return 0.0f;
    }
    return ldexpf(1.0f + (float)(half & 1023) / 1024.0f, exponent - 15);
}

/// Writes the picture into CAPTURE_PATH: its width and height (32 bits each), then its rows of four 16-bit floats.
///
/// @param mapped  The picture, mapped.
/// @param width   Its width, in pixels.
/// @param height  Its height.
static void write_picture(const D3D11_MAPPED_SUBRESOURCE* mapped, const uint32_t width, const uint32_t height) {
    char path[WSMOD_MAX_PATH];
    FILE* file = wsmod_files_install_path(CAPTURE_PATH, path, sizeof path) ? fopen(path, "wb") : nullptr;
    if (!file) {
        wsmod_log("lighting: " CAPTURE_PATH " cannot be written");
        return;
    }
    const uint32_t size[2] = {width, height};
    bool written = fwrite(size, sizeof size, 1, file) == 1;
    for (uint32_t y = 0; y < height && written; y++) {
        const uint8_t* row = (const uint8_t*)mapped->pData + (size_t)y * mapped->RowPitch;
        written = fwrite(row, (size_t)width * 8, 1, file) == 1;
    }
    written = fclose(file) == 0 && written;
    wsmod_log("lighting: the picture is %s " CAPTURE_PATH, written ? "in" : "not whole in");
}

/// By a copy the CPU can read.
void wsmod_hdr_capture_frame(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Texture2D* picture) {
    static uint64_t logged_ms;
    const uint64_t now_ms = GetTickCount64();
    static WSModFileSwitch capture;
    if (logged_ms == 0) {
        (void)wsmod_file_switch_init(&capture, CAPTURE_SWITCH_PATH); // else: never there
    }
    const bool asked = wsmod_file_switch_triggered(&capture, now_ms);
    if (!asked && now_ms - logged_ms < COUNT_INTERVAL_MS) {
        return;
    }
    logged_ms = now_ms;
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D_GetDesc(picture, &desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Texture2D* copy = nullptr;
    if (FAILED(wsmod_d3d11_create_texture_2d(device, &desc, nullptr, &copy))) {
        return;
    }
    ID3D11DeviceContext_CopyResource(context, (ID3D11Resource*)copy, (ID3D11Resource*)picture);
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (SUCCEEDED(ID3D11DeviceContext_Map(context, (ID3D11Resource*)copy, 0, D3D11_MAP_READ, 0, &mapped))) {
        if (asked) {
            write_picture(&mapped, desc.Width, desc.Height);
        }
        uint32_t past[3] = {}; // white, a quarter past it, and twice white
        uint32_t looked = 0;
        float most = 0.0f;
        for (UINT y = 0; y < desc.Height; y += 2) { // every fourth pixel tells enough
            const uint16_t* row = (const uint16_t*)((const uint8_t*)mapped.pData + (size_t)y * mapped.RowPitch);
            for (UINT x = 0; x < desc.Width; x += 2) {
                const uint16_t* pixel = row + (size_t)x * 4;
                const float brightest = fmaxf(number_of(pixel[0]), fmaxf(number_of(pixel[1]), number_of(pixel[2])));
                past[0] += brightest > 1.005f;
                past[1] += brightest > 1.25f;
                past[2] += brightest > 2.0f;
                most = fmaxf(most, brightest);
                looked++;
            }
        }
        ID3D11DeviceContext_Unmap(context, (ID3D11Resource*)copy, 0);
        const double share = 100.0 / (double)(looked > 0 ? looked : 1);
        wsmod_log("lighting: HDR picture: %.3f%% past white, %.3f%% past 1.25, %.3f%% past 2; brightest %.2f",
                  past[0] * share, past[1] * share, past[2] * share, (double)most);
    }
    WSMOD_RELEASE(copy);
}
