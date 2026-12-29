// box_edges.c - see box_edges.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "box_edges.h"

#include <math.h>
#include <string.h>

static constexpr size_t POINT_PICTURE = 12;
/// 16-bit floats, which between 0 and 1 are in the order of their bits: 3.25 pixels of 512 from each edge, and half a
/// pixel. The points of all the boxes that belong at an edge are nearer than the first, and all others further away.
static constexpr uint16_t NEAR_START = 0x1e80;
static constexpr uint16_t NEAR_END = 0x3bf3;
static constexpr uint16_t START = 0x1400;
static constexpr uint16_t END = 0x3bfe;
static constexpr uint16_t ONE = 0x3c00;

static constexpr size_t PIXEL_BYTES = 4;
static constexpr size_t COLORS = 3;
/// How many pixels along the edge, to each side, say how far off the color is about a pixel.
static constexpr ptrdiff_t REACH = 15;
/// More than this (of 255) is something in the painting: a pixel says no more than this of how far off its edge is.
static constexpr float MOST_OFF = 24.0f;
/// How far a mended pixel may be from where the two inside it lead.
static constexpr float LEEWAY = 2.0f;

/// Each of the two numbers by itself: a point in a corner has both changed.
size_t wsmod_box_edges_points(uint8_t* points, const size_t count) {
    size_t changed = 0;
    for (size_t i = 0; i < count; i++) {
        uint8_t* at = points + i * WSMOD_BOX_POINT_BYTES + POINT_PICTURE;
        uint16_t place[2];
        memcpy(place, at, sizeof place);
        const uint16_t was[2] = {place[0], place[1]};
        for (size_t k = 0; k < 2; k++) {
            if (place[k] < NEAR_START) {
                place[k] = START;
            }
            else if (place[k] > NEAR_END && place[k] <= ONE) {
                place[k] = END;
            }
        }
        if (memcmp(was, place, sizeof place) != 0) {
            memcpy(at, place, sizeof place);
            changed++;
        }
    }
    return changed;
}

/// Mends one color along one edge: how far the pixels are off, on average over their neighbors, is taken from them.
///
/// @param edge    The first of the outermost pixels.
/// @param along   How many bytes to the next one along the edge.
/// @param inward  How many to the next one away from it.
static void mend_edge(uint8_t* edge, const ptrdiff_t along, const ptrdiff_t inward) {
    static constexpr ptrdiff_t LAST = (ptrdiff_t)WSMOD_BOX_SIDE - 1;
    float expected[WSMOD_BOX_SIDE];
    float off[WSMOD_BOX_SIDE];
    for (ptrdiff_t i = 0; i <= LAST; i++) {
        const uint8_t* pixel = edge + i * along;
        expected[i] = 2.0f * (float)pixel[inward] - (float)pixel[2 * inward];
        off[i] = fmaxf(fminf((float)*pixel - expected[i], MOST_OFF), -MOST_OFF);
    }
    for (ptrdiff_t i = 0; i <= LAST; i++) {
        float sum = 0.0f;
        for (ptrdiff_t k = i - REACH; k <= i + REACH; k++) {
            // past an end it is the end's
            if (k < 0) {
                sum += off[0];
            }
            else if (k > LAST) {
                sum += off[LAST];
            }
            else {
                sum += off[k];
            }
        }
        uint8_t* pixel = edge + i * along;
        const float inside = (float)pixel[inward];
        const float least = fmaxf(fminf(inside, expected[i]) - LEEWAY, 0.0f);
        const float most = fminf(fmaxf(inside, expected[i]) + LEEWAY, 255.0f);
        const float mended = (float)*pixel - sum / (float)(2 * REACH + 1);
        *pixel = (uint8_t)lroundf(fmaxf(fminf(mended, most), least));
    }
}

/// The left and right edges, then the top and the bottom, a color at a time.
void wsmod_box_edges_picture(uint8_t* pixels) {
    static constexpr ptrdiff_t NEXT = PIXEL_BYTES;
    static constexpr ptrdiff_t ROW = (ptrdiff_t)WSMOD_BOX_SIDE * NEXT;
    static constexpr ptrdiff_t LAST = (ptrdiff_t)WSMOD_BOX_SIDE - 1;
    for (size_t k = 0; k < COLORS; k++) {
        mend_edge(pixels + k, ROW, NEXT);
        mend_edge(pixels + LAST * NEXT + k, ROW, -NEXT);
        mend_edge(pixels + k, NEXT, ROW);
        mend_edge(pixels + LAST * ROW + k, NEXT, -ROW);
    }
}
