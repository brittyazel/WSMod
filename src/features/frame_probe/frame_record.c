// frame_record.c - merging and formatting a frame's draws
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "frame_record.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/// Compares every field but the counts.
bool wsmod_frame_draw_same_pass(const WSModFrameDraw* earlier, const WSModFrameDraw* later) {
    const bool same_shaders = earlier->vs == later->vs && earlier->ps == later->ps;
    const bool same_targets = earlier->ds == later->ds && memcmp(earlier->rt, later->rt, sizeof earlier->rt) == 0;
    const bool same_textures = memcmp(earlier->srv, later->srv, sizeof earlier->srv) == 0;
    const bool same_viewport = earlier->viewport_width == later->viewport_width &&
        earlier->viewport_height == later->viewport_height;
    const bool same_state = earlier->blend == later->blend && earlier->depth_test == later->depth_test &&
        earlier->depth_write == later->depth_write;
    return strcmp(earlier->call, later->call) == 0 && same_shaders && same_targets && same_textures && same_viewport &&
        same_state;
}

/// A line being built: appends stop quietly when `out` is full.
typedef struct {
    char* out;
    size_t size;
    size_t used;
} Line;

/// Appends formatted text to the line, or as much of it as fits.
///
/// @param line    The line being built.
/// @param format  A printf-style format string, followed by its arguments.
static void append(Line* line, const char* format, ...) {
    if (line->used >= line->size) {
        return;
    }
    va_list args;
    va_start(args, format);
    const int written = vsnprintf(line->out + line->used, line->size - line->used, format, args);
    va_end(args);
    if (written > 0) {
        line->used += (size_t)written;
    }
}

/// Appends one texture id: its number, "x" for an untracked texture, "-" for none.
///
/// @param line  The line being built.
/// @param id    The texture's number, WSMOD_FRAME_UNTRACKED, or 0.
static void append_texture(Line* line, const uint32_t id) {
    if (id == 0) {
        append(line, " -");
    }
    else if (id == WSMOD_FRAME_UNTRACKED) {
        append(line, " x");
    }
    else {
        append(line, " %u", id);
    }
}

/// Appends a list of slots up to the last one in use; nothing if all are empty.
///
/// @param line   The line being built.
/// @param label  Written before the list, such as "rt" or "t".
/// @param ids    WSMOD_FRAME_SLOTS texture numbers, slot 0 first.
static void append_slots(Line* line, const char* label, const uint32_t* ids) {
    size_t last = WSMOD_FRAME_SLOTS;
    while (last > 0 && ids[last - 1] == 0) {
        last--;
    }
    if (last == 0) {
        return;
    }
    append(line, " %s", label);
    for (size_t i = 0; i < last; i++) {
        append_texture(line, ids[i]);
    }
}

/// Writes the pass's fields in a fixed order, separated by " | ".
void wsmod_frame_draw_format(const WSModFrameDraw* draw, const uint32_t draws, const uint64_t total_count, char* out,
                             const size_t size) {
    Line line = {out, size, 0};
    if (size == 0) {
        return;
    }
    out[0] = '\0';
    append(&line, "draw x%u %s %llu", draws, draw->call, (unsigned long long)total_count);
    if (draw->instances > 1) {
        append(&line, " (%u instances)", draw->instances);
    }
    append(&line, " | vs %u ps %u |", draw->vs, draw->ps);
    append_slots(&line, "rt", draw->rt);
    if (draw->ds) {
        append(&line, " ds");
        append_texture(&line, draw->ds);
    }
    append(&line, " |");
    append_slots(&line, "t", draw->srv);
    append(&line, " | vp %ux%u", draw->viewport_width, draw->viewport_height);
    if (draw->blend) {
        append(&line, " | blend");
    }
    if (draw->depth_test || draw->depth_write) {
        const char* how = "write";
        if (draw->depth_test) {
            how = draw->depth_write ? "test+write" : "test";
        }
        append(&line, " | depth %s", how);
    }
}

/// The formats a renderer of this age uses for render targets and depth, by DXGI_FORMAT value.
const char* wsmod_dxgi_format_name(const unsigned format) {
    switch (format) {
    case 2: return "R32G32B32A32_FLOAT";
    case 9: return "R16G16B16A16_TYPELESS";
    case 10: return "R16G16B16A16_FLOAT";
    case 11: return "R16G16B16A16_UNORM";
    case 16: return "R32G32_FLOAT";
    case 19: return "R32G8X24_TYPELESS";
    case 20: return "D32_FLOAT_S8X24_UINT";
    case 24: return "R10G10B10A2_UNORM";
    case 26: return "R11G11B10_FLOAT";
    case 27: return "R8G8B8A8_TYPELESS";
    case 28: return "R8G8B8A8_UNORM";
    case 29: return "R8G8B8A8_UNORM_SRGB";
    case 34: return "R16G16_FLOAT";
    case 35: return "R16G16_UNORM";
    case 39: return "R32_TYPELESS";
    case 40: return "D32_FLOAT";
    case 41: return "R32_FLOAT";
    case 44: return "R24G8_TYPELESS";
    case 45: return "D24_UNORM_S8_UINT";
    case 49: return "R8G8_UNORM";
    case 53: return "R16_TYPELESS";
    case 54: return "R16_FLOAT";
    case 55: return "D16_UNORM";
    case 56: return "R16_UNORM";
    case 61: return "R8_UNORM";
    case 65: return "A8_UNORM";
    case 87: return "B8G8R8A8_UNORM";
    case 88: return "B8G8R8X8_UNORM";
    case 90: return "B8G8R8A8_TYPELESS";
    case 91: return "B8G8R8A8_UNORM_SRGB";
    default: return nullptr;
    }
}
