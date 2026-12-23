// clip_stats.c - adding up and wording the counts of clipped light (see clip_stats.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "clip_stats.h"

#include <stdio.h>

/// A count as a share of the pixels.
///
/// @param count   The count.
/// @param pixels  All the pixels; not 0.
/// @return The share, in percent.
static double percent(const uint64_t count, const uint64_t pixels) {
    return 100.0 * (double)count / (double)pixels;
}

/// Adds each count, and keeps the largest clipped share and the highest peak.
void wsmod_clip_stats_add(WSModClipStats* stats, const WSModClipCounts* counts) {
    if (counts->pixels == 0) {
        return;
    }
    stats->frames++;
    stats->pixels += counts->pixels;
    stats->clipped += counts->clipped;
    stats->above_1_25 += counts->above_1_25;
    stats->above_2 += counts->above_2;
    stats->above_4 += counts->above_4;
    stats->invalid += counts->invalid;
    stats->negative += counts->negative;
    const double clipped_percent = percent(counts->clipped, counts->pixels);
    if (clipped_percent > stats->most_percent) {
        stats->most_percent = clipped_percent;
    }
    if (counts->peak > stats->peak) {
        stats->peak = counts->peak;
    }
}

/// Words the averages over every frame added, then zeroes the sums.
bool wsmod_clip_stats_take(WSModClipStats* stats, char* out, const size_t size) {
    if (stats->frames == 0) {
        snprintf(out, size, "%s", "");
        return false;
    }
    snprintf(out, size,
             "%.2f%% of the picture is brighter than white (at most %.2f%% in one frame): %.2f%% above 1.25, %.2f%% "
             "above 2, %.2f%% above 4; the brightest %.2f; %llu pixels not numbers, %llu "
             "below black (%u frames counted)",
             percent(stats->clipped, stats->pixels), stats->most_percent, percent(stats->above_1_25, stats->pixels),
             percent(stats->above_2, stats->pixels), percent(stats->above_4, stats->pixels), (double)stats->peak,
             (unsigned long long)stats->invalid, (unsigned long long)stats->negative, stats->frames);
    const WSModClipStats none = {};
    *stats = none;
    return true;
}
