// sky_file.h - how a sky's file lists its models, once the game has unpacked it (build 16042)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SKY_FILE_H
#define WSMOD_SKY_FILE_H

#include <stddef.h>
#include <stdint.h>

/// Where a file says how many models it has (32 bits), and where they are, in the order of the sky's array.
constexpr size_t WSMOD_SKY_FILE_MODEL_COUNT = 0x2e8;
constexpr size_t WSMOD_SKY_FILE_MODELS = 0x2f0;

/// How a model is at one time of the day (FUN_1407d3560 goes from one to the next).
typedef struct {
    float angles[2]; ///< Its height and way around, in degrees.
    float unused[2];
    float color[3];
    float alpha; ///< How solid it is.
} WSModSkyFileKey;

static_assert(sizeof(WSModSkyFileKey) == 0x20);

/// One of its models.
typedef struct {
    uint16_t layer; ///< What is seen through is drawn from the lowest up.
    uint16_t flags[3]; ///< Not known; suns have some.
    uint64_t path_length; ///< With the 0 at its end.
    const wchar_t* path;
    uint32_t key_count;
    uint32_t unused;
    const uint32_t* times; ///< The keys' times, in seconds since midnight.
    const WSModSkyFileKey* keys;
} WSModSkyFileModel;

static_assert(sizeof(WSModSkyFileModel) == 0x30);

/// The layer the moon has in a sky that goes around (sky_places).
constexpr uint16_t WSMOD_SKY_FILE_MOON_LAYER = 386;

#endif
