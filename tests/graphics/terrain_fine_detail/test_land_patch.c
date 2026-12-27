// test_land_patch.c - host unit tests of `terrain_fine_detail`'s `land_patch`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// The game's 1537 LandPS variants are not in the repository; they were checked by patching all of them and making
// the results with a D3D11 device under Wine (2026-12-22: 1530 patched and made, 7 with no layer to patch; 7,680 reads
// with detail, as many as have their colours or normals used).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/terrain_fine_detail/land_fixture.h"
#include "graphics/terrain_fine_detail/land_patch.h"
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
        out->samples += next.opcode == WSMOD_SHADER_SAMPLE;
        out->gradient_samples += next.opcode == WSMOD_SHADER_SAMPLE_D;
        out->branches += next.opcode == WSMOD_SHADER_IF;
        out->resinfos += next.opcode == WSMOD_SHADER_RESINFO;
        for (size_t j = 1; j < next.length; j++) {
            const uint32_t token = wsmod_shader_word(tokens + 4 * j);
            const uint32_t after = j + 1 < next.length ? wsmod_shader_word(tokens + 4 * (j + 1)) : 0;
            out->finer += token == 0x4108b43d; // sqrt(73)
            out->turned += token == 0x41000000 && after == 0xc0400000; // 8, -3
            const bool cosine = token == 0x3f6fb345; // 8 / sqrt(73)
            out->turns += cosine && (after == 0x3eb3c674 || after == 0xbeb3c674); // 3 / sqrt(73), and less than 0
            out->turns_back += cosine && after == 0xbeb3c674;
        }
    }
    return true;
}

/// Whether the chunk `name` is byte for byte the same in both containers.
///
/// @param a       One container.
/// @param a_size  Its size in bytes.
/// @param b       The other.
/// @param b_size  Its size in bytes.
/// @param name    The chunk's four-character name.
/// @return True if both have the chunk and it is the same.
static bool same_chunk(const uint8_t* a, const size_t a_size, const uint8_t* b, const size_t b_size,
                       const char name[4]) {
    WSModDxbcChunk x;
    WSModDxbcChunk y;
    return wsmod_dxbc_find(a, a_size, name, &x) && wsmod_dxbc_find(b, b_size, name, &y) && x.size == y.size &&
        memcmp(x.data, y.data, x.size) == 0;
}

/// The terrain's signature is recognised; another shader, a cut-short one and nothing are not.
static void test_recognise() {
    CHECK(wsmod_land_patch_is_land(LAND_FIXTURE, sizeof LAND_FIXTURE));
    CHECK(!wsmod_land_patch_is_land(OTHER_FIXTURE, sizeof OTHER_FIXTURE));
    CHECK(!wsmod_land_patch_is_land(LAND_FIXTURE, sizeof LAND_FIXTURE - 4));
    CHECK(!wsmod_land_patch_is_land(nullptr, 0));
}

/// Each of the four layer reads gets a branch with a detail read and a blurred one; each layer's colour and normal
/// reads share one setup (one texture size); four more temporaries; the blend map's read is left alone; the other
/// chunks are copied; the checksum is right and the result is still recognised.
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
    CHECK(after.temps == before.temps + 4 && after.samples == 5 && after.gradient_samples == 8 &&
        after.branches == 4 && after.resinfos == 2);
    CHECK(after.finer == 2 * 2 && after.turned == 2); // in each setup: the two reads' gradients, and the coordinates
    CHECK(after.turns == 4 && after.turns_back == 2); // each normal's y and w turned back; the colours not

    uint8_t sum[16];
    wsmod_dxbc_checksum(out, size, sum);
    CHECK(memcmp(sum, out + 4, 16) == 0);
    CHECK(wsmod_land_patch_is_land(out, size));
    CHECK(same_chunk(LAND_FIXTURE, sizeof LAND_FIXTURE, out, size, "RDEF"));
    CHECK(same_chunk(LAND_FIXTURE, sizeof LAND_FIXTURE, out, size, "ISGN"));
    CHECK(same_chunk(LAND_FIXTURE, sizeof LAND_FIXTURE, out, size, "OSGN"));
    CHECK(same_chunk(LAND_FIXTURE, sizeof LAND_FIXTURE, out, size, "STAT"));

    // show: two more instructions after each of the two colour reads, and the 0.25 of green among the immediates
    const size_t shown_size = wsmod_land_patch(LAND_FIXTURE, sizeof LAND_FIXTURE, true, out, capacity, &reads);
    CHECK(shown_size == size + 2 * 2 * 7 * 4 && reads == 4);
    free(out);
}

/// A normal map read for its height alone gets nothing: only the four reads whose colours or normals are used do, and
/// each layer's two still share one setup.
static void test_height_only() {
    const size_t capacity = wsmod_land_patch_max_size(sizeof HEIGHT_FIXTURE);
    uint8_t* out = malloc(capacity);
    uint32_t reads = 0;
    Code code;
    CHECK(read_code(HEIGHT_FIXTURE, sizeof HEIGHT_FIXTURE, &code) && code.samples == 6);
    const size_t size = wsmod_land_patch(HEIGHT_FIXTURE, sizeof HEIGHT_FIXTURE, false, out, capacity, &reads);
    CHECK(size && reads == 4 && read_code(out, size, &code));
    CHECK(code.samples == 6 && code.gradient_samples == 8 && code.branches == 4 && code.resinfos == 2);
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
    test_recognise();
    test_patch();
    test_height_only();
    test_refuse();
    return check_report();
}
