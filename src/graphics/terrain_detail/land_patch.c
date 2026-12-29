// land_patch.c - inserting the detail reads into LandPS (see land_patch.h)
//
// Only the forms of operands that LandPS's reads have are accepted (utils/shader_code has how a program is laid out).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "land_patch.h"

#include "../../utils/dxbc.h"
#include "../../utils/shader_code.h"
#include "../../utils/shader_rewrite.h"

#include <string.h>

// how every LandPS read names its texture (t, swizzle xyzw) and its sampler
static constexpr uint32_t TEXTURE_OPERAND = 0x00107e46;
static constexpr uint32_t SAMPLER_OPERAND = 0x00106000;

// the components of a register
static constexpr uint32_t X = 0;
static constexpr uint32_t Y = 1;
static constexpr uint32_t Z = 2;
static constexpr uint32_t W = 3;

static constexpr uint32_t XYZW = 0xe4; // the swizzle X, Y, Z, W

// The detail's coordinates are the layer's times the integer matrix (8 -3; 3 8), so the detail is sqrt(73) = 8.54 times
// finer: at 4x small copies of a texture's own shapes, such as clover leaves, could be made out. The matrix also turns
// the detail's grid against the layer's, by 20.6 degrees, so the two do not line up, and maps a shift of whole tiles to
// whole tiles. Each terrain chunk has its own offset in the layer's coordinates, and neighbors differ by whole tiles,
// which is why the layer's texture meets at their edges; a turn by any other angle, such as 37 degrees, would make the
// detail jump there.
// A normal map's bumps lean along its own axes, so what is read there is turned back by the same angle. Its w holds
// the lean along u and its y the one against v (checked on 39 of the game's ground textures: only so are they the
// slopes of a surface).
static constexpr float MATRIX_A = 8.0f;
static constexpr float MATRIX_B = 3.0f;
static constexpr double FINER = 8.544003745317531; // sqrt(73)
static constexpr double FINER_MIPS = 3.094912279440009; // log2 of it
static_assert(FINER * FINER > 72.999999 && FINER * FINER < 73.000001, "the matrix's scale");
static constexpr float SCALE = (float)FINER;
static constexpr float TURN_COS = (float)(MATRIX_A / FINER);
static constexpr float TURN_SIN = (float)(MATRIX_B / FINER);
// Where the ground is magnified so much that the detail is blurred too, as on the layers that are stretched over 64 or
// 128 m, a second detail is added in the same way: the matrix once more, so 73 times finer and turned by twice the
// angle.
static constexpr float TURN_COS_2 = (float)((MATRIX_A * MATRIX_A - MATRIX_B * MATRIX_B) / (FINER * FINER));
static constexpr float TURN_SIN_2 = (float)(2.0 * MATRIX_A * MATRIX_B / (FINER * FINER));

// The fade starts where a texel spans half a pixel (REACH: 1 / 2; at 1 / 4 the detail showed twice as far, but cost
// about twice as much of the graphics card's time) and is whole where it spans SCALE / 2 pixels: FADE times log2(texels
// a pixel, squared) + FADE_START, cut to 0-1.
static constexpr double REACH_MIPS = 1.0; // log2 of 2
static constexpr float FADE = (float)(-0.5 / FINER_MIPS);
static constexpr float FADE_START = (float)(REACH_MIPS / FINER_MIPS);
static constexpr float FADE_START_2 = (float)(REACH_MIPS / FINER_MIPS - 1.0); // where the first detail is whole

static constexpr uint32_t ADDED_TEMPS = 6;

// the most tokens the inserted instructions take for one read (see write_setup and write_detail)
static constexpr size_t SETUP_TOKENS = 203;
static constexpr size_t DETAIL_TOKENS = 134;
static constexpr size_t SHOW_TOKENS = 21;
static constexpr size_t TOKENS_PER_READ = SETUP_TOKENS + DETAIL_TOKENS + SHOW_TOKENS;

// ---------------------------------------------------------------------------------------------------------------
// recognizing the shader

/// Reads one element of a signature chunk (ISGN or OSGN): its name, semantic index, register, and mask.
///
/// @param chunk  The chunk.
/// @param i      The element's number, from 0.
/// @param name   Receives its semantic name, inside the chunk.
/// @param index  Receives its semantic index.
/// @param reg    Receives its register.
/// @param mask   Receives its component mask.
/// @return false if the element or its name is not inside the chunk.
static bool signature_element(const WSModDxbcChunk* chunk, const uint32_t i, const char** name, uint32_t* index,
                              uint32_t* reg, uint32_t* mask) {
    const size_t at = 8 + 24 * (size_t)i;
    if (chunk->size < at + 24) {
        return false;
    }
    const uint32_t name_offset = wsmod_shader_word(chunk->data + at);
    if (name_offset >= chunk->size || !memchr(chunk->data + name_offset, 0, chunk->size - name_offset)) {
        return false;
    }
    *name = (const char*)chunk->data + name_offset;
    *index = wsmod_shader_word(chunk->data + at + 4);
    *reg = wsmod_shader_word(chunk->data + at + 16);
    *mask = chunk->data[at + 20];
    return true;
}

/// Recognizes LandPS by its signatures: the inputs it reads and its four render-target outputs.
bool wsmod_land_patch_is_land(const void* bytecode, const size_t size) {
    WSModDxbcChunk inputs;
    WSModDxbcChunk outputs;
    if (!wsmod_dxbc_valid(bytecode, size) || !wsmod_dxbc_find(bytecode, size, "ISGN", &inputs) ||
        !wsmod_dxbc_find(bytecode, size, "OSGN", &outputs)) {
        return false;
    }
    if (inputs.size < 8 || outputs.size < 8) {
        return false;
    }
    const uint32_t input_count = wsmod_shader_word(inputs.data);
    const uint32_t output_count = wsmod_shader_word(outputs.data);
    if (input_count < 4 || output_count != 4) {
        return false;
    }
    static const struct {
        const char* name;
        uint32_t index;
        uint32_t mask;
    } EXPECTED[4] = {
            {.name = "SV_Position", .index = 0, .mask = 0xf}, {.name = "TEXCOORD", .index = 0, .mask = 0x7},
            {.name = "TEXCOORD", .index = 1, .mask = 0x3}, {.name = "TEXCOORD", .index = 2, .mask = 0xf}
        };
    for (uint32_t i = 0; i < 4; i++) {
        const char* name;
        uint32_t index;
        uint32_t reg;
        uint32_t mask;
        if (!signature_element(&inputs, i, &name, &index, &reg, &mask)) {
            return false;
        }
        const bool same_name = strcmp(name, EXPECTED[i].name) == 0 && index == EXPECTED[i].index;
        if (!same_name || reg != i || mask != EXPECTED[i].mask) {
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
// the patch

/// One of LandPS's reads: `sample r[dest].mask, r[coord].swizzle, t[slot], s[sampler]`.
typedef struct {
    uint32_t dest;
    uint32_t mask;
    uint32_t coord;
    uint32_t coord_x; // the components of r[coord] that hold the coordinates
    uint32_t coord_y;
    const uint32_t* texture; // the read's texture and sampler operands (two tokens each), copied as they are
    const uint32_t* sampler;
} Read;

/// Reads an instruction (its nine tokens) as a plain `sample` from a temporary into a temporary.
///
/// @param tokens  The instruction's tokens.
/// @param out     Receives the read's registers, mask, coordinate components, and its texture and
///                sampler operands (pointers into `tokens`).
/// @return false if it is not that form.
static bool plain_read(const uint32_t tokens[9], Read* out) {
    if ((tokens[1] & ~(0xfu << 4)) != WSMOD_SHADER_TEMP_MASK ||
        (tokens[3] & ~(0xffu << 4)) != WSMOD_SHADER_TEMP_SWIZZLE ||
        tokens[5] != TEXTURE_OPERAND || tokens[7] != SAMPLER_OPERAND) {
        return false;
    }
    out->dest = tokens[2];
    out->mask = tokens[1] >> 4 & 0xf;
    out->coord = tokens[4];
    const uint32_t swz = tokens[3] >> 4 & 0xff;
    out->coord_x = swz & 3;
    out->coord_y = swz >> 2 & 3;
    out->texture = tokens + 5;
    out->sampler = tokens + 7;
    return true;
}

/// Writes how far apart the coordinates of neighboring pixels are.
///
/// @param writer  The writer.
/// @param read    The read.
/// @param t0      The first of the added temporaries.
static void write_footprint(WSModShaderWriter* writer, const Read* read, const uint32_t t0) {
    const uint32_t t1 = t0 + 1;
    const uint32_t t2 = t0 + 2;
    const uint32_t coord = wsmod_shader_swizzle(read->coord_x, read->coord_y, read->coord_x, read->coord_y);

    // the layer's footprint: the longer of the coordinates' screen derivatives, squared, in t2.x
    wsmod_shader_op(writer, WSMOD_SHADER_DERIV_RTX, 5, 0); // deriv_rtx t1.xy, coord
    wsmod_shader_dst(writer, t1, 0x3);
    wsmod_shader_src(writer, read->coord, coord);
    wsmod_shader_op(writer, WSMOD_SHADER_DERIV_RTY, 5, 0); // deriv_rty t1.zw, coord
    wsmod_shader_dst(writer, t1, 0xc);
    wsmod_shader_src(writer, read->coord, coord);
    wsmod_shader_op(writer, WSMOD_SHADER_DP2, 7, 0); // dp2 t2.x, t1.xy, t1.xy
    wsmod_shader_dst(writer, t2, 0x1);
    wsmod_shader_src(writer, t1, wsmod_shader_swizzle(X, Y, X, X));
    wsmod_shader_src(writer, t1, wsmod_shader_swizzle(X, Y, X, X));
    wsmod_shader_op(writer, WSMOD_SHADER_DP2, 7, 0); // dp2 t2.y, t1.zw, t1.zw
    wsmod_shader_dst(writer, t2, 0x2);
    wsmod_shader_src(writer, t1, wsmod_shader_swizzle(Z, W, Z, Z));
    wsmod_shader_src(writer, t1, wsmod_shader_swizzle(Z, W, Z, Z));
    wsmod_shader_op(writer, WSMOD_SHADER_MAX, 7, 0); // max t2.x, t2.x, t2.y
    wsmod_shader_dst(writer, t2, 0x1);
    wsmod_shader_src(writer, t2, wsmod_shader_swizzle(X, X, X, X));
    wsmod_shader_src(writer, t2, wsmod_shader_swizzle(Y, Y, Y, Y));
}

/// Writes how large the texture is, and a texel of it.
///
/// @param writer  The writer.
/// @param read    The read.
/// @param t0      The first of the added temporaries.
static void write_texel_size(WSModShaderWriter* writer, const Read* read, const uint32_t t0) {
    const uint32_t t1 = t0 + 1;

    // the texture's width in t1.x and one texel, 1 / width, in t1.y. The width stands for the height too: nearly
    // all of the game's ground textures are square
    wsmod_shader_op(writer, WSMOD_SHADER_RESINFO, 7, 0); // resinfo t1.x, l(0), t[n]
    wsmod_shader_dst(writer, t1, 0x1);
    wsmod_shader_imm1(writer, 0);
    wsmod_shader_put_all(writer, read->texture, 2);
    wsmod_shader_op(writer, WSMOD_SHADER_DIV, 7, 0); // div t1.y, l(1), t1.x
    wsmod_shader_dst(writer, t1, 0x2);
    wsmod_shader_imm1(writer, wsmod_shader_float_bits(1.0f));
    wsmod_shader_src(writer, t1, wsmod_shader_swizzle(X, X, X, X));
}

/// Writes how blurred each of the added reads is.
///
/// @param writer  The writer.
/// @param t0      The first of the added temporaries.
static void write_gradients(WSModShaderWriter* writer, const uint32_t t0) {
    const uint32_t t1 = t0 + 1;
    const uint32_t t2 = t0 + 2;
    const uint32_t t4 = t0 + 4;
    const uint32_t t5 = t0 + 5;

    // the gradients the detail reads are made with. The fine read's is never under a texel: closer than that
    // both reads would come from the top mip, be the same, and the grain would vanish where the ground is most
    // magnified (the layers with the largest tiles, close up)
    wsmod_shader_op(writer, WSMOD_SHADER_SQRT, 5, 0); // sqrt t2.y, t2.x
    wsmod_shader_dst(writer, t2, 0x2);
    wsmod_shader_src(writer, t2, wsmod_shader_swizzle(X, X, X, X));
    wsmod_shader_op(writer, WSMOD_SHADER_MUL, 7, 0); // mul t0.z, t2.y, l(scale)
    wsmod_shader_dst(writer, t0, 0x4);
    wsmod_shader_src(writer, t2, wsmod_shader_swizzle(Y, Y, Y, Y));
    wsmod_shader_imm1(writer, wsmod_shader_float_bits(SCALE));
    wsmod_shader_op(writer, WSMOD_SHADER_MUL, 7, 0); // mul t4.z, t0.z, l(scale)
    wsmod_shader_dst(writer, t4, 0x4);
    wsmod_shader_src(writer, t0, wsmod_shader_swizzle(Z, Z, Z, Z));
    wsmod_shader_imm1(writer, wsmod_shader_float_bits(SCALE));
    wsmod_shader_op(writer, WSMOD_SHADER_MAX, 7, 0); // max t4.z, t4.z, t1.y
    wsmod_shader_dst(writer, t4, 0x4);
    wsmod_shader_src(writer, t4, wsmod_shader_swizzle(Z, Z, Z, Z));
    wsmod_shader_src(writer, t1, wsmod_shader_swizzle(Y, Y, Y, Y));
    wsmod_shader_op(writer, WSMOD_SHADER_MUL, 7, 0); // mul t5.z, t4.z, l(scale)
    wsmod_shader_dst(writer, t5, 0x4);
    wsmod_shader_src(writer, t4, wsmod_shader_swizzle(Z, Z, Z, Z));
    wsmod_shader_imm1(writer, wsmod_shader_float_bits(SCALE));
    wsmod_shader_op(writer, WSMOD_SHADER_MOV, 5, 0); // mov t4.w, l(0)
    wsmod_shader_dst(writer, t4, 0x8);
    wsmod_shader_imm1(writer, 0);
    wsmod_shader_op(writer, WSMOD_SHADER_MOV, 5, 0); // mov t5.w, l(0)
    wsmod_shader_dst(writer, t5, 0x8);
    wsmod_shader_imm1(writer, 0);
    wsmod_shader_op(writer, WSMOD_SHADER_MAX, 7, 0); // max t0.z, t0.z, t1.y
    wsmod_shader_dst(writer, t0, 0x4);
    wsmod_shader_src(writer, t0, wsmod_shader_swizzle(Z, Z, Z, Z));
    wsmod_shader_src(writer, t1, wsmod_shader_swizzle(Y, Y, Y, Y));
    wsmod_shader_op(writer, WSMOD_SHADER_MUL, 7, 0); // mul t2.z, t0.z, l(scale)
    wsmod_shader_dst(writer, t2, 0x4);
    wsmod_shader_src(writer, t0, wsmod_shader_swizzle(Z, Z, Z, Z));
    wsmod_shader_imm1(writer, wsmod_shader_float_bits(SCALE));
    wsmod_shader_op(writer, WSMOD_SHADER_MOV, 5, 0); // mov t0.w, l(0)
    wsmod_shader_dst(writer, t0, 0x8);
    wsmod_shader_imm1(writer, 0);
    wsmod_shader_op(writer, WSMOD_SHADER_MOV, 5, 0); // mov t2.w, l(0)
    wsmod_shader_dst(writer, t2, 0x8);
    wsmod_shader_imm1(writer, 0);
}

/// Writes how much of the detail shows, and of the second one.
///
/// @param writer  The writer.
/// @param t0      The first of the added temporaries.
static void write_fade(WSModShaderWriter* writer, const uint32_t t0) {
    const uint32_t t1 = t0 + 1;
    const uint32_t t2 = t0 + 2;
    const uint32_t t5 = t0 + 5;

    // the fade: 0 where a texel is half a pixel or smaller, 1 where it is SCALE / 2 pixels or larger (log of 0 is
    // -inf: 1)
    wsmod_shader_op(writer, WSMOD_SHADER_MUL, 7, 0); // mul t2.x, t2.x, t1.x
    wsmod_shader_dst(writer, t2, 0x1);
    wsmod_shader_src(writer, t2, wsmod_shader_swizzle(X, X, X, X));
    wsmod_shader_src(writer, t1, wsmod_shader_swizzle(X, X, X, X));
    wsmod_shader_op(writer, WSMOD_SHADER_MUL, 7, 0); // mul t2.x, t2.x, t1.x
    wsmod_shader_dst(writer, t2, 0x1);
    wsmod_shader_src(writer, t2, wsmod_shader_swizzle(X, X, X, X));
    wsmod_shader_src(writer, t1, wsmod_shader_swizzle(X, X, X, X));
    wsmod_shader_op(writer, WSMOD_SHADER_LOG, 5, 0); // log t2.x, t2.x
    wsmod_shader_dst(writer, t2, 0x1);
    wsmod_shader_src(writer, t2, wsmod_shader_swizzle(X, X, X, X));
    wsmod_shader_op(writer, WSMOD_SHADER_MAD, 9, WSMOD_SHADER_SATURATE); // mad_sat t5.x, t2.x, l(fade), l(fade_start_2)
    wsmod_shader_dst(writer, t5, 0x1);
    wsmod_shader_src(writer, t2, wsmod_shader_swizzle(X, X, X, X));
    wsmod_shader_imm1(writer, wsmod_shader_float_bits(FADE));
    wsmod_shader_imm1(writer, wsmod_shader_float_bits(FADE_START_2));
    wsmod_shader_op(writer, WSMOD_SHADER_LT, 7, 0); // lt t5.y, l(0), t5.x
    wsmod_shader_dst(writer, t5, 0x2);
    wsmod_shader_imm1(writer, 0);
    wsmod_shader_src(writer, t5, wsmod_shader_swizzle(X, X, X, X));
    wsmod_shader_op(writer, WSMOD_SHADER_MAD, 9, WSMOD_SHADER_SATURATE); // mad_sat t2.x, t2.x, l(fade), l(fade_start)
    wsmod_shader_dst(writer, t2, 0x1);
    wsmod_shader_src(writer, t2, wsmod_shader_swizzle(X, X, X, X));
    wsmod_shader_imm1(writer, wsmod_shader_float_bits(FADE));
    wsmod_shader_imm1(writer, wsmod_shader_float_bits(FADE_START));
    wsmod_shader_op(writer, WSMOD_SHADER_LT, 7, 0); // lt t2.y, l(0), t2.x
    wsmod_shader_dst(writer, t2, 0x2);
    wsmod_shader_imm1(writer, 0);
    wsmod_shader_src(writer, t2, wsmod_shader_swizzle(X, X, X, X));
}

/// Writes where the added reads are.
///
/// @param writer  The writer.
/// @param read    The read.
/// @param t0      The first of the added temporaries.
static void write_coordinates(WSModShaderWriter* writer, const Read* read, const uint32_t t0) {
    const uint32_t t4 = t0 + 4;
    const uint32_t coord = wsmod_shader_swizzle(read->coord_x, read->coord_y, read->coord_x, read->coord_y);

    // the detail's coordinates
    wsmod_shader_op(writer, WSMOD_SHADER_DP2, 10, 0); // dp2 t0.x, coord, l(a, -b, 0, 0)
    wsmod_shader_dst(writer, t0, 0x1);
    wsmod_shader_src(writer, read->coord, coord);
    wsmod_shader_imm4(writer, MATRIX_A, -MATRIX_B, 0.0f, 0.0f);
    wsmod_shader_op(writer, WSMOD_SHADER_DP2, 10, 0); // dp2 t0.y, coord, l(b, a, 0, 0)
    wsmod_shader_dst(writer, t0, 0x2);
    wsmod_shader_src(writer, read->coord, coord);
    wsmod_shader_imm4(writer, MATRIX_B, MATRIX_A, 0.0f, 0.0f);
    wsmod_shader_op(writer, WSMOD_SHADER_DP2, 10, 0); // dp2 t4.x, t0.xy, l(a, -b, 0, 0)
    wsmod_shader_dst(writer, t4, 0x1);
    wsmod_shader_src(writer, t0, wsmod_shader_swizzle(X, Y, X, X));
    wsmod_shader_imm4(writer, MATRIX_A, -MATRIX_B, 0.0f, 0.0f);
    wsmod_shader_op(writer, WSMOD_SHADER_DP2, 10, 0); // dp2 t4.y, t0.xy, l(b, a, 0, 0)
    wsmod_shader_dst(writer, t4, 0x2);
    wsmod_shader_src(writer, t0, wsmod_shader_swizzle(X, Y, X, X));
    wsmod_shader_imm4(writer, MATRIX_B, MATRIX_A, 0.0f, 0.0f);
}

/// Writes what goes before a read, from its coordinates (which the read may overwrite), into the added temporaries:
///   t0.xy  the detail's coordinates: the layer's, turned and times SCALE
///   t0.zw  (g, 0): the detail read's gradient length in both directions (the same, so the hardware filters it
///          trilinearly, not with the sampler's 16x anisotropy: one lookup instead of up to sixteen); at least a texel
///   t2.zw  (g * SCALE, 0): the blurred read's, log2(SCALE) mips coarser
///   t2.x   the fade; t2.y not 0 where it is above 0
///   t4, t5 the same as t0 and t2, for the second detail
/// The color and normal reads of a layer share their coordinates, so the second of a pair reuses all this.
/// At most SETUP_TOKENS tokens.
///
/// @param writer  The writer.
/// @param read    The read.
/// @param t0      The first of the ADDED_TEMPS temporaries after the shader's own (t0 above).
static void write_setup(WSModShaderWriter* writer, const Read* read, const uint32_t t0) {
    write_footprint(writer, read, t0);
    write_texel_size(writer, read, t0);
    write_gradients(writer, t0);
    write_fade(writer, t0);
    write_coordinates(writer, read, t0);
}

/// For `show`: after a color read, adds green everywhere, the fade as red, and the second detail's as blue. SHOW_TOKENS
/// tokens.
///
/// @param writer  The writer.
/// @param read    The color read.
/// @param t0      The first added temporary, as for write_setup.
static void write_show(WSModShaderWriter* writer, const Read* read, const uint32_t t0) {
    const uint32_t t2 = t0 + 2;
    wsmod_shader_op(writer, WSMOD_SHADER_ADD, 7, 0); // add r[dest].x, r[dest].x, t2.x
    wsmod_shader_dst(writer, read->dest, 0x1);
    wsmod_shader_src(writer, read->dest, wsmod_shader_swizzle(X, X, X, X));
    wsmod_shader_src(writer, t2, wsmod_shader_swizzle(X, X, X, X));
    wsmod_shader_op(writer, WSMOD_SHADER_ADD, 7, 0); // add r[dest].y, r[dest].y, l(0.25)
    wsmod_shader_dst(writer, read->dest, 0x2);
    wsmod_shader_src(writer, read->dest, wsmod_shader_swizzle(Y, Y, Y, Y));
    wsmod_shader_imm1(writer, wsmod_shader_float_bits(0.25f));
    wsmod_shader_op(writer, WSMOD_SHADER_ADD, 7, 0); // add r[dest].z, r[dest].z, t5.x
    wsmod_shader_dst(writer, read->dest, 0x4);
    wsmod_shader_src(writer, read->dest, wsmod_shader_swizzle(Z, Z, Z, Z));
    wsmod_shader_src(writer, t0 + 5, wsmod_shader_swizzle(X, X, X, X));
}

/// One of the two details: its registers, filled by write_setup, and the angle its coordinates are turned by.
typedef struct {
    uint32_t coords; // t0 or t4
    uint32_t fade; // t2 or t5
    float turn_cos;
    float turn_sin;
} Detail;

/// Writes the two reads of a detail and adds the fine one less the blurred one, times the fade, to what the game's read
/// got; a normal's y and w turned back first, as the detail's coordinates are turned.
///
/// @param writer      The writer.
/// @param read        The read.
/// @param detail      Which detail.
/// @param t1          A register to work in.
/// @param t3          Another.
/// @param added_mask  The components of the read's destination the detail is added to: rgb, or a normal's y and w.
/// @param normal      Whether it is a normal map's read.
static void write_added(WSModShaderWriter* writer, const Read* read, const Detail* detail, const uint32_t t1,
                        const uint32_t t3, const uint32_t added_mask, const bool normal) {
    wsmod_shader_op(writer, WSMOD_SHADER_SAMPLE_D, 13, 0); // sample_d t1, coords.xy, t[n], s[n], coords.zw, coords.wz
    wsmod_shader_dst(writer, t1, 0xf);
    wsmod_shader_src(writer, detail->coords, wsmod_shader_swizzle(X, Y, X, X));
    wsmod_shader_put_all(writer, read->texture, 2);
    wsmod_shader_put_all(writer, read->sampler, 2);
    wsmod_shader_src(writer, detail->coords, wsmod_shader_swizzle(Z, W, Z, Z));
    wsmod_shader_src(writer, detail->coords, wsmod_shader_swizzle(W, Z, W, W));
    wsmod_shader_op(writer, WSMOD_SHADER_SAMPLE_D, 13, 0); // sample_d t3, coords.xy, t[n], s[n], fade.zw, fade.wz
    wsmod_shader_dst(writer, t3, 0xf);
    wsmod_shader_src(writer, detail->coords, wsmod_shader_swizzle(X, Y, X, X));
    wsmod_shader_put_all(writer, read->texture, 2);
    wsmod_shader_put_all(writer, read->sampler, 2);
    wsmod_shader_src(writer, detail->fade, wsmod_shader_swizzle(Z, W, Z, Z));
    wsmod_shader_src(writer, detail->fade, wsmod_shader_swizzle(W, Z, W, W));
    wsmod_shader_op(writer, WSMOD_SHADER_ADD, 8, 0); // add t1, t1, -t3
    wsmod_shader_dst(writer, t1, 0xf);
    wsmod_shader_src(writer, t1, XYZW);
    wsmod_shader_src_negated(writer, t3, XYZW);
    uint32_t added = t1;
    if (normal) {
        wsmod_shader_op(writer, WSMOD_SHADER_DP2, 10, 0); // dp2 t3.y, t1.yw, l(cos, sin, 0, 0)
        wsmod_shader_dst(writer, t3, 0x2);
        wsmod_shader_src(writer, t1, wsmod_shader_swizzle(Y, W, Y, Y));
        wsmod_shader_imm4(writer, detail->turn_cos, detail->turn_sin, 0.0f, 0.0f);
        wsmod_shader_op(writer, WSMOD_SHADER_DP2, 10, 0); // dp2 t3.w, t1.wy, l(cos, -sin, 0, 0)
        wsmod_shader_dst(writer, t3, 0x8);
        wsmod_shader_src(writer, t1, wsmod_shader_swizzle(W, Y, W, W));
        wsmod_shader_imm4(writer, detail->turn_cos, -detail->turn_sin, 0.0f, 0.0f);
        added = t3;
    }
    wsmod_shader_op(writer, WSMOD_SHADER_MAD, 9, 0); // mad r[dest].mask, added, fade.x, r[dest]
    wsmod_shader_dst(writer, read->dest, added_mask);
    wsmod_shader_src(writer, added, XYZW);
    wsmod_shader_src(writer, detail->fade, wsmod_shader_swizzle(X, X, X, X));
    wsmod_shader_src(writer, read->dest, XYZW);
}

/// Writes what goes after a read: where the first fade is above 0 its detail, and there, where the second one is, that
/// one's. Elsewhere, most of the screen, nothing more is read. At most DETAIL_TOKENS tokens.
///
/// @param writer      The writer.
/// @param read        The read.
/// @param t0          The first added temporary, as for write_setup.
/// @param added_mask  The components of the read's destination the detail is added to: rgb, or a normal's y and w.
/// @param normal      Whether it is a normal map's read.
static void write_detail(WSModShaderWriter* writer, const Read* read, const uint32_t t0, const uint32_t added_mask,
                         const bool normal) {
    const Detail first = {.coords = t0, .fade = t0 + 2, .turn_cos = TURN_COS, .turn_sin = TURN_SIN};
    const Detail finer = {.coords = t0 + 4, .fade = t0 + 5, .turn_cos = TURN_COS_2, .turn_sin = TURN_SIN_2};
    wsmod_shader_op(writer, WSMOD_SHADER_IF, 3, WSMOD_SHADER_IF_NONZERO); // if_nz t2.y
    wsmod_shader_src_scalar(writer, first.fade, Y);
    write_added(writer, read, &first, t0 + 1, t0 + 3, added_mask, normal);
    wsmod_shader_op(writer, WSMOD_SHADER_IF, 3, WSMOD_SHADER_IF_NONZERO); // if_nz t5.y
    wsmod_shader_src_scalar(writer, finer.fade, Y);
    write_added(writer, read, &finer, t0 + 1, t0 + 3, added_mask, normal);
    wsmod_shader_op(writer, WSMOD_SHADER_ENDIF, 1, 0);
    wsmod_shader_op(writer, WSMOD_SHADER_ENDIF, 1, 0);
}

/// The input's size plus room for the instructions added around every texture read it could hold.
size_t wsmod_land_patch_max_size(const size_t size) {
    // a read is 9 tokens, so a shader of `size` bytes has fewer than size / 36 of them
    return size + (size / 36 + 1) * TOKENS_PER_READ * 4;
}

/// Rewrites the code of the SHDR chunk into `writer`: the version, the length (written last), dcl_temps raised by
/// ADDED_TEMPS, and each layer read of t0-t7 with the setup before it (unless the last instruction was a read that
/// set it up for the same coordinates) and the detail after it; every other instruction as it was.
///
/// @param code    The chunk's code, which need not be aligned.
/// @param count   How many tokens it has; its own length token must agree.
/// @param show    Tint the colors (write_show).
/// @param writer  The writer.
/// @param reads   Receives how many reads got detail.
/// @return false if the code is not as expected, `writer` is too small, or no read got detail.
static bool patch_code(const uint8_t* code, const size_t count, const bool show, WSModShaderWriter* writer,
                       uint32_t* reads) {
    if (count < WSMOD_SHADER_FIRST_INSTRUCTION || wsmod_shader_word(code + 4) != count) {
        return false;
    }
    wsmod_shader_put(writer, wsmod_shader_word(code)); // the version
    wsmod_shader_put(writer, 0); // the length, written at the end
    uint32_t first_added = UINT32_MAX;
    *reads = 0;
    // the setup in the added temporaries is for these coordinates while set: the last instruction was a read with
    // detail from them, and it did not overwrite them
    bool setup_valid = false;
    uint32_t setup_coord[2] = {};
    for (size_t i = WSMOD_SHADER_FIRST_INSTRUCTION; i < count;) {
        WSModShaderInstruction next;
        if (!wsmod_shader_instruction(code, count, i, &next)) {
            return false;
        }
        const size_t length = next.length;
        uint32_t tokens[9]; // the instruction's first tokens
        const size_t known = length < 9 ? length : 9;
        for (size_t j = 0; j < known; j++) {
            tokens[j] = wsmod_shader_word(code + 4 * (i + j));
        }
        if (next.opcode == WSMOD_SHADER_DCL_TEMPS && length == 2) {
            first_added = tokens[1];
            wsmod_shader_put(writer, next.token);
            wsmod_shader_put(writer, tokens[1] + ADDED_TEMPS);
            i += length;
            continue;
        }
        // every read in LandPS is nine tokens with no extended opcode; a layer's (t0-t7) is from a temporary into a
        // temporary. Anything else is a variant this does not know.
        if (next.opcode == WSMOD_SHADER_SAMPLE && (length != 9 || next.token >> 31 || tokens[5] != TEXTURE_OPERAND)) {
            return false;
        }
        if (next.opcode == WSMOD_SHADER_SAMPLE && tokens[6] < 8) {
            Read read;
            if (first_added == UINT32_MAX || !plain_read(tokens, &read)) {
                return false;
            }
            const bool color = tokens[6] < 4;
            const uint32_t added_mask = (color ? 0x7u : 0xau) & read.mask; // rgb; or the normal's y and w
            // some variants read a layer's normal map first for its height alone, to move the ground's coordinates by:
            // detail in its other components would show nowhere
            if (wsmod_shader_used_later(code, count, i + length, read.dest, added_mask)) {
                if (!setup_valid || setup_coord[0] != tokens[3] || setup_coord[1] != tokens[4]) {
                    write_setup(writer, &read, first_added);
                }
                wsmod_shader_put_all(writer, tokens, 9); // the game's read, as it was
                write_detail(writer, &read, first_added, added_mask, !color);
                if (show && color) {
                    write_show(writer, &read, first_added);
                }
                setup_valid = read.dest != read.coord;
                setup_coord[0] = tokens[3];
                setup_coord[1] = tokens[4];
                (*reads)++;
                i += length;
                continue;
            }
        }
        setup_valid = false;
        for (size_t j = 0; j < length; j++) {
            wsmod_shader_put(writer, wsmod_shader_word(code + 4 * (i + j)));
        }
        i += length;
    }
    return *reads > 0;
}

/// What patch_code is told and says, through wsmod_shader_rewrite.
typedef struct {
    bool show;
    uint32_t reads;
} Patch;

/// Hands the code to patch_code (see WSModShaderRewrite).
///
/// @param context  A Patch.
/// @param code     The code.
/// @param count    Its length in tokens.
/// @param writer   Receives the new one.
/// @return What patch_code returns.
static bool rewrite(void* context, const uint8_t* code, const size_t count, WSModShaderWriter* writer) {
    Patch* patch = context;
    return patch_code(code, count, patch->show, writer, &patch->reads);
}

/// The container with the reads patched.
size_t wsmod_land_patch(const void* bytecode, const size_t size, const bool show, uint8_t* out, const size_t out_size,
                        uint32_t* reads) {
    Patch patch = {.show = show};
    size_t patched = 0;
    if (wsmod_land_patch_is_land(bytecode, size)) {
        patched = wsmod_shader_rewrite(bytecode, size, rewrite, &patch, out, out_size);
    }
    if (reads) {
        *reads = patched ? patch.reads : 0;
    }
    return patched;
}
