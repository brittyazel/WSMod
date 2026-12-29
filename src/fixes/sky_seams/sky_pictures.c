// sky_pictures.c - see sky_pictures.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_pictures.h"

#include "box_edges.h"

#include <stddef.h>
#include <string.h>

/// The file: "XFG", its version, width, and height, up to 0x70; then the picture in ten sizes, the smallest first.
static constexpr size_t FILE_WIDTH = 0x08;
static constexpr size_t HEADER_BYTES = 0x70;
static constexpr size_t PICTURE_BYTES = WSMOD_BOX_SIDE * WSMOD_BOX_SIDE * 4;
static constexpr size_t SMALLER_BYTES = (PICTURE_BYTES - 4) / 3;
/// The sizes of 1 to 16 pixels, which a picture is known by.
static constexpr size_t KNOWN_BY_BYTES = (1 + 4 + 16 + 64 + 256) * 4;

/// The pictures, as FNV-1a of those.
static const uint64_t PICTURES[] = {
        0x8da1c04e41df1084, // Sky_Skydome_EverstarGrove_Main_002: West
        0x41943e7a4635d8bd, // East
        0x43473d11eb843f27, // top
        0xeffa507089dc84db, // north
        0x0674eaba1be62173, // South
        0x5f69ae327ac14b8f, // Sky_Skydome_EverstarGrove_FireArea_001: West
        0x6f93f2b5f1d0b579, // East
        0xc2fff0fae7fc055c, // north
        0x99279de93efe79da, // South
    };

/// By its size, its sides, and the hash.
uint8_t* wsmod_sky_picture(uint8_t* file, const uint64_t size) {
    if (!file || size < HEADER_BYTES + SMALLER_BYTES + PICTURE_BYTES) {
        return nullptr;
    }
    uint32_t sides[2];
    memcpy(sides, file + FILE_WIDTH, sizeof sides);
    if (sides[0] != WSMOD_BOX_SIDE || sides[1] != WSMOD_BOX_SIDE) {
        return nullptr;
    }
    uint64_t hash = 0xcbf29ce484222325;
    for (size_t i = 0; i < KNOWN_BY_BYTES; i++) {
        hash = (hash ^ file[HEADER_BYTES + i]) * 0x100000001b3;
    }
    for (size_t i = 0; i < sizeof PICTURES / sizeof PICTURES[0]; i++) {
        if (PICTURES[i] == hash) {
            return file + HEADER_BYTES + SMALLER_BYTES;
        }
    }
    return nullptr;
}
