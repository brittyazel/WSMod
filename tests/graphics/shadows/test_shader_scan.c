// test_shader_scan.c - host unit tests of `shadows`' `shader_scan`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/shadows/shader_scan.h"
#include <stdint.h>
#include <string.h>

/// Writes a DXBC blob with one SHDR chunk: a dcl_sampler in the given mode, then ret. The checksum is left zero.
///
/// @param out     Receives the blob; 68 bytes.
/// @param mode    The sampler's mode: 0 default, 1 comparison.
/// @param length  The dcl_sampler's own length in tokens (3 in real bytecode; 0 makes it malformed).
/// @return The blob's size.
static size_t make_dxbc(unsigned char* out, const uint32_t mode, const uint32_t length) {
    const uint32_t program[] = {
            0x00000040, 6, 0x5a | (mode << 11) | (length << 24), 0x00106000, 0, 0x0100003e,
        };
    constexpr uint32_t chunk_size = sizeof program;
    constexpr uint32_t total = 32 + 4 + 8 + chunk_size;
    memset(out, 0, total);
    memcpy(out, "DXBC", 4);
    memcpy(out + 24, &total, 4);
    constexpr uint32_t chunks = 1;
    constexpr uint32_t offset = 36;
    memcpy(out + 28, &chunks, 4);
    memcpy(out + 32, &offset, 4);
    memcpy(out + 36, "SHDR", 4);
    memcpy(out + 40, &chunk_size, 4);
    memcpy(out + 44, program, sizeof program);
    return total;
}

/// A comparison sampler is found in the SHDR chunk; a default one, a malformed program, a blob cut short and anything
/// that is not DXBC are not.
static void test_shader_scan() {
    unsigned char blob[128];
    size_t size = make_dxbc(blob, 1, 3);
    CHECK(wsmod_shader_scan_compares(blob, size));
    CHECK(!wsmod_shader_scan_compares(blob, size - 8)); // shorter than its own size field says
    size = make_dxbc(blob, 0, 3);
    CHECK(!wsmod_shader_scan_compares(blob, size));
    size = make_dxbc(blob, 0, 0); // an instruction of length 0 would never advance
    CHECK(!wsmod_shader_scan_compares(blob, size));
    CHECK(!wsmod_shader_scan_compares(nullptr, 0));
    CHECK(!wsmod_shader_scan_compares("not a shader at all, but long enough", 36));
}

/// Writes a DXBC blob with one ISGN chunk of `count` elements. The checksum is left zero.
///
/// @param out      Receives the blob.
/// @param names    The elements' semantic names.
/// @param indices  Their semantic indices.
/// @param count    How many elements.
/// @return The blob's size.
static size_t make_isgn(unsigned char* out, const char* const* names, const uint32_t* indices, const uint32_t count) {
    unsigned char chunk[512] = {};
    memcpy(chunk, &count, 4);
    constexpr uint32_t eight = 8;
    memcpy(chunk + 4, &eight, 4);
    uint32_t text = 8 + count * 24; // the names follow the elements
    for (uint32_t e = 0; e < count; e++) {
        memcpy(chunk + 8 + e * 24, &text, 4);
        memcpy(chunk + 8 + e * 24 + 4, &indices[e], 4);
        const size_t length = strlen(names[e]) + 1;
        memcpy(chunk + text, names[e], length);
        text += (uint32_t)length;
    }
    const uint32_t chunk_size = (text + 3) & ~3u;
    const uint32_t total = 32 + 4 + 8 + chunk_size;
    memset(out, 0, total);
    memcpy(out, "DXBC", 4);
    memcpy(out + 24, &total, 4);
    constexpr uint32_t chunks = 1;
    constexpr uint32_t offset = 36;
    memcpy(out + 28, &chunks, 4);
    memcpy(out + 32, &offset, 4);
    memcpy(out + 36, "ISGN", 4);
    memcpy(out + 40, &chunk_size, 4);
    memcpy(out + 44, chunk, chunk_size);
    return total;
}

/// ModelVS's three inputs (2026-12-16): bone indices without a second texture coordinate is a character's; with one,
/// the environment's; without bones, a static model's. Not DXBC, or cut short: no.
static void test_shader_scan_character() {
    unsigned char blob[512];
    const char* const character[] = {
            "POSITION", "COLOR", "BLENDINDICES", "BLENDWEIGHT", "COLOR", "COLOR", "TEXCOORD", "POSITION",
        };
    constexpr uint32_t character_indices[] = {0, 2, 0, 0, 0, 1, 0, 1};
    size_t size = make_isgn(blob, character, character_indices, 8);
    CHECK(wsmod_shader_scan_character_vertex(blob, size));
    CHECK(!wsmod_shader_scan_character_vertex(blob, size - 8)); // shorter than its own size field says
    CHECK(!wsmod_shader_scan_compares(blob, size)); // no program at all
    const char* const environment[] = {
            "POSITION", "COLOR", "COLOR", "COLOR", "BLENDINDICES", "BLENDWEIGHT", "COLOR", "COLOR", "TEXCOORD",
            "TEXCOORD", "POSITION",
        };
    constexpr uint32_t environment_indices[] = {0, 2, 3, 4, 0, 0, 0, 1, 0, 1, 1};
    size = make_isgn(blob, environment, environment_indices, 11);
    CHECK(!wsmod_shader_scan_character_vertex(blob, size));
    const char* const fixed[] = {"POSITION", "COLOR", "TEXCOORD", "POSITION"};
    constexpr uint32_t fixed_indices[] = {0, 2, 0, 1};
    size = make_isgn(blob, fixed, fixed_indices, 4);
    CHECK(!wsmod_shader_scan_character_vertex(blob, size));
    size = make_dxbc(blob, 1, 3); // a program, no signature
    CHECK(!wsmod_shader_scan_character_vertex(blob, size));
    CHECK(!wsmod_shader_scan_character_vertex(nullptr, 0));
    CHECK(!wsmod_shader_scan_character_vertex("not a shader at all, but long enough", 36));
}

/// Runs test_shader_scan and test_shader_scan_character.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_shader_scan();
    test_shader_scan_character();
    return check_report();
}
