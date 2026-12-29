// test_land_patch.c - host unit tests of `terrain_detail`'s `land_patch`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// The game's 1537 LandPS variants are not in the repository; they were checked by patching all of them and making
// the results with a D3D11 device under Wine (2026-12-22: 1530 patched and made, 7 with no layer to patch; 7,680 reads
// with detail, as many as have their colors or normals used).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/terrain_detail/land_fixture.h"
#include "graphics/terrain_detail/land_patch.h"
#include "utils/dxbc.h"
#include "utils/shader_code.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/// What a shader's code holds, counted by walking its SHDR chunk.
typedef struct {
    uint32_t temps;
    uint32_t samples;
    uint32_t gradient_samples;
    uint32_t branches;
    uint32_t resinfos;
    uint32_t finer; // times the immediate 8.54 appears: how much finer the detail is
    uint32_t turned; // of an immediate (8, -3): the first row of the matrix the detail's coordinates get
    uint32_t turns; // of an immediate (cos, sin) or (cos, -sin) of the angle those are turned by
    uint32_t turns_back; // of them, the ones with -sin
    uint32_t starts; // the immediate appears that has the first fade start where a texel spans half a pixel
    uint32_t starts_2; // the one that has the second start where the first is whole
    uint32_t turns_2; // the same of twice the angle, which the second detail is turned by
    uint32_t turns_back_2;
} Code;

/// Counts what a shader's code holds by walking the instructions of its SHDR chunk.
///
/// @param bytecode  The shader.
/// @param size      Its size in bytes.
/// @param out       Receives the counts.
/// @return False if the container is not valid, has no SHDR chunk, its length token is not the chunk's, or an
///         instruction's length is 0 or runs past the end.
static bool read_code(const uint8_t* bytecode, const size_t size, Code* out) {
    memset(out, 0, sizeof *out);
    WSModDxbcChunk shdr;
    if (!wsmod_dxbc_valid(bytecode, size) || !wsmod_dxbc_find(bytecode, size, "SHDR", &shdr)) {
        return false;
    }
    const size_t count = shdr.size / 4;
    if (wsmod_shader_word(shdr.data + 4) != count) {
        return false;
    }
    WSModShaderInstruction next;
    for (size_t i = WSMOD_SHADER_FIRST_INSTRUCTION; i < count; i += next.length) {
        if (!wsmod_shader_instruction(shdr.data, count, i, &next)) {
            return false;
        }
        const uint8_t* tokens = shdr.data + 4 * i;
        out->temps = next.opcode == WSMOD_SHADER_DCL_TEMPS ? wsmod_shader_word(tokens + 4) : out->temps;
        if (next.opcode == WSMOD_SHADER_SAMPLE) {
            out->samples++;
        }
        if (next.opcode == WSMOD_SHADER_SAMPLE_D) {
            out->gradient_samples++;
        }
        if (next.opcode == WSMOD_SHADER_IF) {
            out->branches++;
        }
        if (next.opcode == WSMOD_SHADER_RESINFO) {
            out->resinfos++;
        }
        for (size_t j = 1; j < next.length; j++) {
            const uint32_t token = wsmod_shader_word(tokens + 4 * j);
            const uint32_t after = j + 1 < next.length ? wsmod_shader_word(tokens + 4 * (j + 1)) : 0;
            // sqrt(73)
            if (token == 0x4108b43d) {
                out->finer++;
            }
            // 8, -3
            if (token == 0x41000000 && after == 0xc0400000) {
                out->turned++;
            }
            const bool cosine = token == 0x3f6fb345; // 8 / sqrt(73)
            // 3 / sqrt(73), and less than 0
            if (cosine && (after == 0x3eb3c674 || after == 0xbeb3c674)) {
                out->turns++;
            }
            if (cosine && after == 0xbeb3c674) {
                out->turns_back++;
            }
            // 2 / log2(73)
            if (token == 0x3ea56ecc) {
                out->starts++;
            }
            // that less 1
            if (token == 0xbf2d489a) {
                out->starts_2++;
            }
            const bool cosine_2 = token == 0x3f40e070; // 55 / 73
            // 48 / 73, and less than 0
            if (cosine_2 && (after == 0x3f28542a || after == 0xbf28542a)) {
                out->turns_2++;
            }
            if (cosine_2 && after == 0xbf28542a) {
                out->turns_back_2++;
            }
        }
    }
    return true;
}

/// Whether the chunk `name` is byte for byte the same in both containers.
///
/// @param first   One container.
/// @param first_size  Its size in bytes.
/// @param second  The other.
/// @param second_size  Its size in bytes.
/// @param name    The chunk's four-character name.
/// @return True if both have the chunk and it is the same.
static bool same_chunk(const uint8_t* first, const size_t first_size, const uint8_t* second, const size_t second_size,
                       const char name[4]) {
    WSModDxbcChunk first_chunk;
    WSModDxbcChunk second_chunk;
    return wsmod_dxbc_find(first, first_size, name, &first_chunk) &&
        wsmod_dxbc_find(second, second_size, name, &second_chunk) && first_chunk.size == second_chunk.size &&
        memcmp(first_chunk.data, second_chunk.data, first_chunk.size) == 0;
}

/// The terrain's signature is recognized; another shader, a cut-short one, and nothing are not.
static void test_recognize() {
    CHECK(wsmod_land_patch_is_land(LAND_FIXTURE, sizeof LAND_FIXTURE));
    CHECK(!wsmod_land_patch_is_land(OTHER_FIXTURE, sizeof OTHER_FIXTURE));
    CHECK(!wsmod_land_patch_is_land(LAND_FIXTURE, sizeof LAND_FIXTURE - 4));
    CHECK(!wsmod_land_patch_is_land(nullptr, 0));
}

/// Each of the four layer reads gets a branch with a detail read and a blurred one, and in it another with the second
/// detail's; each layer's color and normal
/// reads share one setup (one texture size); six more temporaries; the blend map's read is left alone; the other
/// chunks are copied; the checksum is right and the result is still recognized.
static void test_patch() {
    const size_t capacity = wsmod_land_patch_max_size(sizeof LAND_FIXTURE);
    uint8_t* out = malloc(capacity);
    uint32_t reads = 0;
    const size_t size = wsmod_land_patch(LAND_FIXTURE, sizeof LAND_FIXTURE, false, out, capacity, &reads);
    CHECK(size > sizeof LAND_FIXTURE && size <= capacity && reads == 4);

    Code before;
    Code after;
    CHECK(read_code(LAND_FIXTURE, sizeof LAND_FIXTURE, &before) && before.samples == 5 && !before.gradient_samples);
    CHECK(read_code(out, size, &after));
    CHECK(after.temps == before.temps + 6 && after.samples == 5 && after.gradient_samples == 16 &&
        after.branches == 8 && after.resinfos == 2);
    CHECK(after.finer == 2 * 4 && after.turned == 2 * 2); // in each setup: four gradients, and two details' coordinates
    CHECK(after.turns == 4 && after.turns_back == 2); // each normal's y and w turned back; the colors not
    CHECK(after.starts == 2 && after.starts_2 == 2);
    CHECK(after.turns_2 == 4 && after.turns_back_2 == 2);

    uint8_t sum[16];
    wsmod_dxbc_checksum(out, size, sum);
    CHECK(memcmp(sum, out + 4, 16) == 0);
    CHECK(wsmod_land_patch_is_land(out, size));
    CHECK(same_chunk(LAND_FIXTURE, sizeof LAND_FIXTURE, out, size, "RDEF"));
    CHECK(same_chunk(LAND_FIXTURE, sizeof LAND_FIXTURE, out, size, "ISGN"));
    CHECK(same_chunk(LAND_FIXTURE, sizeof LAND_FIXTURE, out, size, "OSGN"));
    CHECK(same_chunk(LAND_FIXTURE, sizeof LAND_FIXTURE, out, size, "STAT"));

    // show: three more instructions after each of the two color reads
    const size_t shown_size = wsmod_land_patch(LAND_FIXTURE, sizeof LAND_FIXTURE, true, out, capacity, &reads);
    CHECK(shown_size == size + 2 * 3 * 7 * 4 && reads == 4);
    free(out);
}

/// A normal map read for its height alone gets nothing: only the four reads whose colors or normals are used do, and
/// each layer's two still share one setup.
static void test_height_only() {
    const size_t capacity = wsmod_land_patch_max_size(sizeof HEIGHT_FIXTURE);
    uint8_t* out = malloc(capacity);
    uint32_t reads = 0;
    Code code;
    CHECK(read_code(HEIGHT_FIXTURE, sizeof HEIGHT_FIXTURE, &code) && code.samples == 6);
    const size_t size = wsmod_land_patch(HEIGHT_FIXTURE, sizeof HEIGHT_FIXTURE, false, out, capacity, &reads);
    CHECK(size && reads == 4 && read_code(out, size, &code));
    CHECK(code.samples == 6 && code.gradient_samples == 16 && code.branches == 8 && code.resinfos == 2);
    free(out);
}

/// Nothing is made for another shader, a buffer too small, or a layer read in a form the patch does not know (here, one
/// with an extended opcode token).
static void test_refuse() {
    const size_t capacity = wsmod_land_patch_max_size(sizeof LAND_FIXTURE);
    uint8_t* out = malloc(capacity);
    uint32_t reads = 1;
    CHECK(!wsmod_land_patch(OTHER_FIXTURE, sizeof OTHER_FIXTURE, false, out, capacity, &reads) && reads == 0);
    CHECK(!wsmod_land_patch(LAND_FIXTURE, sizeof LAND_FIXTURE, false, out, sizeof LAND_FIXTURE + 64, nullptr));

    uint8_t copy[sizeof LAND_FIXTURE];
    memcpy(copy, LAND_FIXTURE, sizeof copy);
    WSModDxbcChunk shdr;
    CHECK(wsmod_dxbc_find(copy, sizeof copy, "SHDR", &shdr));
    bool marked = false;
    for (size_t i = 0; i + 4 <= shdr.size && !marked; i += 4) {
        if (wsmod_shader_word(shdr.data + i) == 0x09000045) {
            // the first `sample`, a layer's
            constexpr uint32_t extended = 0x89000045;
            memcpy(copy + (shdr.data - copy) + i, &extended, 4);
            marked = true;
        }
    }
    CHECK(marked && !wsmod_land_patch(copy, sizeof copy, false, out, capacity, nullptr));
    free(out);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_recognize();
    test_patch();
    test_height_only();
    test_refuse();
    return check_report();
}
