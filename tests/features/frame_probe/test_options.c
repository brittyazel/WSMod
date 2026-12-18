// test_options.c - host unit tests of `frame_probe`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "features/frame_probe/options.h"

OPTIONS_READER(read_frame_probe, WSModFrameProbeOptions, wsmod_frame_probe_options_read)

static void test_options() {
    char err[256];
    check_options("frame_probe", WSMOD_FRAME_PROBE_KEYS, WSMOD_FRAME_PROBE_DEFAULT_SETTINGS, read_frame_probe,
                  sizeof(WSModFrameProbeOptions), false);

    WSModFrameProbeOptions frame_probe;
    CHECK(read_options("frame_probe", "", read_frame_probe, &frame_probe, err, sizeof err) && frame_probe.frames == 1 &&
        !frame_probe.detail);
    CHECK(read_options("frame_probe", "detail = yes\n", read_frame_probe, &frame_probe, err, sizeof err) &&
        frame_probe.detail);
    CHECK(rejects("frame_probe", read_frame_probe, "frames = 0\n", "expected a number from 1 to 8"));
}

int main() {
    test_options();
    return check_report();
}
