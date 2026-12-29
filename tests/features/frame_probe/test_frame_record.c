// test_frame_record.c - host unit tests of `frame_probe`'s `frame_record`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "features/frame_probe/frame_record.h"
#include <string.h>

/// Draws of one pass merge, the line names every part, empty slots are left off.
static void test_frame_record() {
    WSModFrameDraw draw = {
            .call = "DrawIndexed", .count = 36, .instances = 1, .vs = 3, .ps = 45, .ds = 2,
            .viewport_width = 3440, .viewport_height = 1440, .depth_test = true, .depth_write = true
        };
    draw.rt[0] = 7;
    draw.srv[0] = 7;
    draw.srv[1] = WSMOD_FRAME_UNTRACKED;
    draw.srv[3] = 12;
    WSModFrameDraw next = draw;
    next.count = 900;
    CHECK(wsmod_frame_draw_same_pass(&draw, &next));
    next.srv[3] = 13;
    CHECK(!wsmod_frame_draw_same_pass(&draw, &next));
    next = draw;
    next.call = "Draw";
    CHECK(!wsmod_frame_draw_same_pass(&draw, &next));
    next = draw;
    next.blend = true;
    CHECK(!wsmod_frame_draw_same_pass(&draw, &next));

    char line[256];
    wsmod_frame_draw_format(&draw, 12, 4320, line, sizeof line);
    CHECK(strcmp(line, "draw x12 DrawIndexed 4320 | vs 3 ps 45 | rt 7 ds 2 | t 7 x - 12 | vp 3440x1440 | "
        "depth test+write") == 0);

    WSModFrameDraw fullscreen = {
            .call = "DrawInstanced", .count = 4, .instances = 2, .vs = 1, .ps = 9,
            .viewport_width = 52, .viewport_height = 52, .blend = true
        };
    fullscreen.rt[0] = WSMOD_FRAME_UNTRACKED;
    wsmod_frame_draw_format(&fullscreen, 1, 4, line, sizeof line);
    CHECK(strcmp(line, "draw x1 DrawInstanced 4 (2 instances) | vs 1 ps 9 | rt x | | vp 52x52 | blend") == 0);

    char tiny[8];
    wsmod_frame_draw_format(&draw, 1, 36, tiny, sizeof tiny);
    CHECK(strlen(tiny) == sizeof tiny - 1); // cut off, still terminated

    CHECK(strcmp(wsmod_dxgi_format_name(10), "R16G16B16A16_FLOAT") == 0);
    CHECK(strcmp(wsmod_dxgi_format_name(45), "D24_UNORM_S8_UINT") == 0);
    CHECK(wsmod_dxgi_format_name(999) == nullptr);
}

/// Runs test_frame_record.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_frame_record();
    return check_report();
}
