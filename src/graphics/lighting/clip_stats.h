// clip_stats - how much of the picture is brighter than an 8-bit light target can hold, from the counts of clip_cs
//
// clip_cs (lighting.hlsl) counts the pixels of one frame's light by brightness; this adds up the frames counted between
// two log lines and words the line. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_CLIP_STATS_H
#define WSMOD_LIGHTING_CLIP_STATS_H

#include <stddef.h>
#include <stdint.h>

/// One frame's counts, laid out as clip_cs writes them. A pixel's brightness is its brightest channel, 1 = white; each
/// count holds the pixels of the ones after it too (above_2 those above 4, say).
typedef struct {
    uint32_t pixels; ///< All of them.
    uint32_t clipped; ///< Brighter than white: what 8 bits cut off.
    uint32_t above_1_25;
    uint32_t above_2;
    uint32_t above_4;
    uint32_t invalid; ///< A channel is infinite or not a number (in none of the other counts but `pixels`).
    uint32_t negative; ///< A channel is below black, which 8 bits stored as black.
    float peak; ///< The brightest channel of any pixel.
} WSModClipCounts;

/// The frames counted since the last line. Zero-initialised, it holds none.
typedef struct {
    uint32_t frames;
    uint64_t pixels;
    uint64_t clipped;
    uint64_t above_1_25;
    uint64_t above_2;
    uint64_t above_4;
    uint64_t invalid;
    uint64_t negative;
    double most_percent; ///< The largest share of one frame that was clipped.
    float peak;
} WSModClipStats;

/// Call with each frame's counts to add them up. A frame with no pixels is left out.
///
/// @param stats   The sums.
/// @param counts  The frame's counts.
void wsmod_clip_stats_add(WSModClipStats* stats, const WSModClipCounts* counts);

/// Call to word the sums for the log, and start again from none.
///
/// @param stats  The sums; none afterwards.
/// @param out    Receives the text.
/// @param size   Size of `out`, in bytes.
/// @return False if no frame was added (`out` is then an empty string).
[[nodiscard]] bool wsmod_clip_stats_take(WSModClipStats* stats, char* out, size_t size);

#endif
