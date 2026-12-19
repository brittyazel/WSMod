// test_lighting_shaders.c - host unit tests of `ssao`'s `lighting_shaders`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/ssao/lighting_shaders.h"
#include <string.h>

/// The game's lighting shaders are found by checksum (bytes 4-19), with LightSunSkyPS's variant; anything else is not
/// one. #49, FillPS and LightPS are ones the game loaded in a frame_probe capture.
static void test_lighting_shaders() {
    const struct {
        const char* checksum;
        WSModLightingRole role;
        int variant;
    } known[] = {
            {
                .checksum = "\x0b\x2d\x13\x1b\x24\xb9\xfb\x4b\x97\xd8\xfa\x3f\x9a\x60\x45\xda",
                .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 49
            },
            {
                .checksum = "\x02\x48\xe0\xf7\x1d\x0d\xaf\x48\x25\xad\x32\x83\x5b\x2e\x1c\xdc",
                .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 48
            },
            {
                .checksum = "\xdc\x56\xc0\x5d\xf6\x39\xb1\x44\xa3\x05\x4a\x65\xf0\xfd\x89\xa5",
                .role = WSMOD_LIGHTING_FILL, .variant = -1
            },
            {
                .checksum = "\x0a\x24\x62\xc6\x9d\x3e\xd1\x53\xd1\xea\x50\x8d\x23\x6c\xd7\x42",
                .role = WSMOD_LIGHTING_POINT, .variant = -1
            },
            {
                .checksum = "\x00\x83\x8f\x34\xfd\xf3\xde\x36\x84\x88\x5e\x6a\xce\x84\xcc\xbd",
                .role = WSMOD_LIGHTING_SUN, .variant = 44
            }, // first
            {
                .checksum = "\xfa\x60\x18\x07\x72\x20\xfb\xc0\xc4\xbd\xed\x04\x43\x74\xab\x49",
                .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 64
            }, // last
        };
    unsigned char code[32] = {'D', 'X', 'B', 'C'};
    for (size_t i = 0; i < sizeof known / sizeof known[0]; i++) {
        memcpy(code + 4, known[i].checksum, 16);
        const WSModLightingShader found = wsmod_lighting_shader(code, sizeof code);
        CHECK(found.role == known[i].role);
        CHECK(found.variant == known[i].variant);
        CHECK(wsmod_lighting_shader(code, 19).role == WSMOD_LIGHTING_NONE); // too short to hold the checksum
        code[0] = 'X';
        CHECK(wsmod_lighting_shader(code, sizeof code).role == WSMOD_LIGHTING_NONE); // not DXBC
        code[0] = 'D';
    }
    memset(code + 4, 0, 16);
    CHECK(wsmod_lighting_shader(code, sizeof code).role == WSMOD_LIGHTING_NONE); // some other shader
    CHECK(wsmod_lighting_shader(code, sizeof code).variant == -1);
    code[4] = 0xfb; // past the last row
    CHECK(wsmod_lighting_shader(code, sizeof code).role == WSMOD_LIGHTING_NONE);
    CHECK(wsmod_lighting_shader(nullptr, 32).role == WSMOD_LIGHTING_NONE);
}

/// Runs test_lighting_shaders.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_lighting_shaders();
    return check_report();
}
