// land_patch.c - inserting the detail reads into LandPS (see land_patch.h)
//
// Shader model 4 code is a list of 32-bit tokens. An instruction's first token holds its opcode (bits 0-10), the
// saturate flag (bit 13) and its length in tokens (bits 24-30); its operands follow, each a token that says what it
// is (a temporary register with a write mask or a swizzle, an immediate, a texture, a sampler) and an index or the
// immediate's values. Only the forms written below are used, and only those LandPS's reads have are accepted.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "land_patch.h"

#include "../../utils/dxbc.h"

#include <math.h>
#include <string.h>

// opcodes (D3D10_SB_OPCODE_*)
enum {
    OP_ADD = 0,
    OP_DERIV_RTX = 11,
    OP_DERIV_RTY = 12,
    OP_DIV = 14,
    OP_DP2 = 15,
    OP_ENDIF = 21,
    OP_IF = 31,
    OP_LOG = 47,
    OP_LT = 49,
    OP_MAD = 50,
    OP_MAX = 52,
    OP_CUSTOMDATA = 53,
    OP_MOV = 54,
    OP_MUL = 56,
    OP_RESINFO = 61,
    OP_RET = 62,
    OP_SQRT = 75,
    OP_SAMPLE = 69,
    OP_SAMPLE_D = 73,
    OP_DCL_TEMPS = 104,
};

static constexpr uint32_t SATURATE = 1u << 13;
static constexpr uint32_t IF_NONZERO = 1u << 18; // `if` tests for a value that is not zero

// operand tokens: a temporary register with a write mask (bits 4-7) or a swizzle (bits 4-11), 1D-indexed
static constexpr uint32_t TEMP_MASK = 0x00100002;
static constexpr uint32_t TEMP_SWIZZLE = 0x00100006;
static constexpr uint32_t TEMP_SCALAR = 0x0010000a; // one component (bits 4-5), as fxc writes an `if`'s condition
static constexpr uint32_t NEGATE = 0x80000000; // the operand has an extended token...
static constexpr uint32_t NEGATE_TOKEN = 0x00000041; // ...that negates it
static constexpr uint32_t IMMEDIATE_1 = 0x00004001; // one 32-bit immediate
static constexpr uint32_t IMMEDIATE_4 = 0x00004002; // four
// how every LandPS read names its texture (t, swizzle xyzw) and its sampler
static constexpr uint32_t TEXTURE_OPERAND = 0x00107e46;
static constexpr uint32_t SAMPLER_OPERAND = 0x00106000;

static constexpr uint32_t X = 0;
static constexpr uint32_t Y = 1;
static constexpr uint32_t Z = 2;
static constexpr uint32_t W = 3;

/// A swizzle, as an operand token holds it: two bits a component, the one read into x first.
///
/// @param a  The component (X, Y, Z or W) read into x.
/// @param b  The one read into y.
/// @param c  The one read into z.
/// @param d  The one read into w.
/// @return The 8 bits, to shift into the operand token's bits 4-11.
static uint32_t swizzle(const uint32_t a, const uint32_t b, const uint32_t c, const uint32_t d) {
    return a | b << 2 | c << 4 | d << 6;
}

static constexpr uint32_t XYZW = 0xe4; // swizzle(X, Y, Z, W)

// The detail's coordinates are the layer's times the integer matrix (a -b; b a): a = `scale`, b about a third of it.
// That turns the detail's grid against the layer's (14 degrees at 4x), so the two do not line up, and maps a shift
// of whole tiles to whole tiles. Each terrain chunk has its own offset in the layer's coordinates, and neighbours
// differ by whole tiles, which is why the layer's texture meets at their edges; a turn by any other angle, such as
// 37 degrees, would make the detail jump there. The detail's frequency is sqrt(a^2 + b^2) times the layer's.
// A normal map's bumps lean along its own axes, so what is read there is turned back by the same angle. Its w holds
// the lean along u and its y the one against v (checked on 39 of the game's ground textures: only so are they the
// slopes of a surface).

static constexpr uint32_t ADDED_TEMPS = 4;

// the most tokens the inserted instructions take for one read (see write_setup and write_detail)
static constexpr size_t SETUP_TOKENS = 143;
static constexpr size_t DETAIL_TOKENS = 67;
static constexpr size_t SHOW_TOKENS = 14;
static constexpr size_t TOKENS_PER_READ = SETUP_TOKENS + DETAIL_TOKENS + SHOW_TOKENS;

/// A 32-bit little-endian word at `p`, which need not be aligned.
///
/// @param p  Where the word starts.
/// @return The word.
static uint32_t read32(const uint8_t* p) {
    uint32_t v;
    memcpy(&v, p, sizeof v);
    return v;
}

/// The bits of a float, for an immediate operand.
///
/// @param f  The float.
/// @return Its 32 bits.
static uint32_t float_bits(const float f) {
    uint32_t v;
    memcpy(&v, &f, sizeof v);
    return v;
}

// ---------------------------------------------------------------------------------------------------------------
// recognising the shader

/// Reads one element of a signature chunk (ISGN or OSGN): its name, semantic index, register and mask.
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
    const uint32_t name_offset = read32(chunk->data + at);
    if (name_offset >= chunk->size || !memchr(chunk->data + name_offset, 0, chunk->size - name_offset)) {
        return false;
    }
    *name = (const char*)chunk->data + name_offset;
    *index = read32(chunk->data + at + 4);
    *reg = read32(chunk->data + at + 16);
    *mask = chunk->data[at + 20];
    return true;
}

/// Recognises LandPS by its signatures: the inputs it reads and its four render-target outputs.
bool wsmod_land_patch_is_land(const void* bytecode, const size_t size) {
    WSModDxbcChunk inputs;
    WSModDxbcChunk outputs;
    if (!wsmod_dxbc_valid(bytecode, size) || !wsmod_dxbc_find(bytecode, size, "ISGN", &inputs) ||
        !wsmod_dxbc_find(bytecode, size, "OSGN", &outputs) || inputs.size < 8 || outputs.size < 8 ||
        read32(outputs.data) != 4 || read32(inputs.data) < 4) {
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
        if (!signature_element(&inputs, i, &name, &index, &reg, &mask) || strcmp(name, EXPECTED[i].name) != 0 ||
            index != EXPECTED[i].index || reg != i || mask != EXPECTED[i].mask) {
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
// writing tokens

typedef struct {
    uint32_t* tokens;
    size_t count;
    size_t capacity;
    bool full; // a write did not fit
} Writer;

/// Appends one token; past the capacity, marks the writer full and drops it.
///
/// @param w      The writer.
/// @param token  The token.
static void put(Writer* w, const uint32_t token) {
    if (w->count >= w->capacity) {
        w->full = true;
        return;
    }
    w->tokens[w->count++] = token;
}

/// Appends `count` tokens unchanged.
///
/// @param w       The writer.
/// @param tokens  The tokens.
/// @param count   How many.
static void put_all(Writer* w, const uint32_t* tokens, const size_t count) {
    for (size_t i = 0; i < count; i++) {
        put(w, tokens[i]);
    }
}

/// An instruction's first token.
///
/// @param w       The writer.
/// @param opcode  One of the OP_ values.
/// @param length  How many tokens the instruction has, this one included.
/// @param flags   SATURATE, IF_NONZERO or 0.
static void op(Writer* w, const uint32_t opcode, const uint32_t length, const uint32_t flags) {
    put(w, opcode | flags | length << 24);
}

/// A destination operand: temporary register `reg` with write mask `mask`.
///
/// @param w     The writer.
/// @param reg   The temporary's number.
/// @param mask  The write mask: bit 0 x to bit 3 w.
static void dst(Writer* w, const uint32_t reg, const uint32_t mask) {
    put(w, TEMP_MASK | mask << 4);
    put(w, reg);
}

/// A source operand: temporary register `reg` with swizzle `swz`.
///
/// @param w    The writer.
/// @param reg  The temporary's number.
/// @param swz  The swizzle, from swizzle().
static void src(Writer* w, const uint32_t reg, const uint32_t swz) {
    put(w, TEMP_SWIZZLE | swz << 4);
    put(w, reg);
}

/// A source operand negated: temporary register `reg` with swizzle `swz` and the negate modifier token.
///
/// @param w    The writer.
/// @param reg  The temporary's number.
/// @param swz  The swizzle, from swizzle().
static void src_negated(Writer* w, const uint32_t reg, const uint32_t swz) {
    put(w, TEMP_SWIZZLE | swz << 4 | NEGATE);
    put(w, NEGATE_TOKEN);
    put(w, reg);
}

/// A one-component immediate operand (32 bits).
///
/// @param w     The writer.
/// @param bits  The value's bits (a float's from float_bits).
static void imm1(Writer* w, const uint32_t bits) {
    put(w, IMMEDIATE_1);
    put(w, bits);
}

/// A four-component immediate operand of floats.
///
/// @param w  The writer.
/// @param a  x.
/// @param b  y.
/// @param c  z.
/// @param d  w.
static void imm4(Writer* w, const float a, const float b, const float c, const float d) {
    put(w, IMMEDIATE_4);
    put(w, float_bits(a));
    put(w, float_bits(b));
    put(w, float_bits(c));
    put(w, float_bits(d));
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
/// @param t    The instruction's tokens.
/// @param out  Receives the read's registers, mask, coordinate components and its texture and
///             sampler operands (pointers into `t`).
/// @return false if it is not that form.
static bool plain_read(const uint32_t t[9], Read* out) {
    if ((t[1] & ~(0xfu << 4)) != TEMP_MASK || (t[3] & ~(0xffu << 4)) != TEMP_SWIZZLE || t[5] != TEXTURE_OPERAND ||
        t[7] != SAMPLER_OPERAND) {
        return false;
    }
    out->dest = t[2];
    out->mask = t[1] >> 4 & 0xf;
    out->coord = t[4];
    const uint32_t swz = t[3] >> 4 & 0xff;
    out->coord_x = swz & 3;
    out->coord_y = swz >> 2 & 3;
    out->texture = t + 5;
    out->sampler = t + 7;
    return true;
}

/// The constants the inserted code uses, worked out once.
typedef struct {
    float fade; // multiplies log2(texels per pixel squared): -1 / (2 log2 scale), so the fade goes 0 to 1 over
    // a factor of `scale`
    float fade_start; // added to it: log2(reach) / log2(scale), so it starts at a texel of 1 / reach pixels
    float strength;
    float scale;
    float matrix_a; // a and b of the matrix (see above)
    float matrix_b;
    float turn_cos; // of the angle the matrix turns by
    float turn_sin;
} Constants;

/// A source operand selecting one component of temporary register `reg`.
///
/// @param w          The writer.
/// @param reg        The temporary's number.
/// @param component  The component, 0-3 (X to W).
static void src_scalar(Writer* w, const uint32_t reg, const uint32_t component) {
    put(w, TEMP_SCALAR | component << 4);
    put(w, reg);
}

/// Writes what goes before a read, from its coordinates (which the read may overwrite), into the added temporaries:
///   t0.xy  the detail's coordinates: the layer's, turned and times `scale`
///   t0.zw  (g, 0): the detail read's gradient length in both directions (the same, so the hardware filters it
///          trilinearly, not with the sampler's 16x anisotropy: one lookup instead of up to sixteen); at least a texel
///   t2.zw  (g * scale, 0): the blurred read's, log2(scale) mips coarser
///   t2.x   the fade times the strength; t2.y not 0 where it is above 0
/// The colour and normal reads of a layer share their coordinates, so the second of a pair reuses all this.
/// At most SETUP_TOKENS tokens.
///
/// @param w   The writer.
/// @param r   The read.
/// @param t0  The first of the ADDED_TEMPS temporaries after the shader's own (t0 above).
/// @param k   The constants.
static void write_setup(Writer* w, const Read* r, const uint32_t t0, const Constants* k) {
    const uint32_t t1 = t0 + 1;
    const uint32_t t2 = t0 + 2;
    const uint32_t coord = swizzle(r->coord_x, r->coord_y, r->coord_x, r->coord_y);

    // the layer's footprint: the longer of the coordinates' screen derivatives, squared, in t2.x
    op(w, OP_DERIV_RTX, 5, 0); // deriv_rtx t1.xy, coord
    dst(w, t1, 0x3);
    src(w, r->coord, coord);
    op(w, OP_DERIV_RTY, 5, 0); // deriv_rty t1.zw, coord
    dst(w, t1, 0xc);
    src(w, r->coord, coord);
    op(w, OP_DP2, 7, 0); // dp2 t2.x, t1.xy, t1.xy
    dst(w, t2, 0x1);
    src(w, t1, swizzle(X, Y, X, X));
    src(w, t1, swizzle(X, Y, X, X));
    op(w, OP_DP2, 7, 0); // dp2 t2.y, t1.zw, t1.zw
    dst(w, t2, 0x2);
    src(w, t1, swizzle(Z, W, Z, Z));
    src(w, t1, swizzle(Z, W, Z, Z));
    op(w, OP_MAX, 7, 0); // max t2.x, t2.x, t2.y
    dst(w, t2, 0x1);
    src(w, t2, swizzle(X, X, X, X));
    src(w, t2, swizzle(Y, Y, Y, Y));

    // the texture's width in t1.x and one texel, 1 / width, in t1.y. The width stands for the height too: nearly
    // all of the game's ground textures are square
    op(w, OP_RESINFO, 7, 0); // resinfo t1.x, l(0), t[n]
    dst(w, t1, 0x1);
    imm1(w, 0);
    put_all(w, r->texture, 2);
    op(w, OP_DIV, 7, 0); // div t1.y, l(1), t1.x
    dst(w, t1, 0x2);
    imm1(w, float_bits(1.0f));
    src(w, t1, swizzle(X, X, X, X));

    // the gradients the detail reads are made with. The fine read's is never under a texel: closer than that
    // both reads would come from the top mip, be the same, and the grain would vanish where the ground is most
    // magnified (the layers with the largest tiles, close up)
    op(w, OP_SQRT, 5, 0); // sqrt t2.y, t2.x
    dst(w, t2, 0x2);
    src(w, t2, swizzle(X, X, X, X));
    op(w, OP_MUL, 7, 0); // mul t0.z, t2.y, l(scale)
    dst(w, t0, 0x4);
    src(w, t2, swizzle(Y, Y, Y, Y));
    imm1(w, float_bits(k->scale));
    op(w, OP_MAX, 7, 0); // max t0.z, t0.z, t1.y
    dst(w, t0, 0x4);
    src(w, t0, swizzle(Z, Z, Z, Z));
    src(w, t1, swizzle(Y, Y, Y, Y));
    op(w, OP_MUL, 7, 0); // mul t2.z, t0.z, l(scale)
    dst(w, t2, 0x4);
    src(w, t0, swizzle(Z, Z, Z, Z));
    imm1(w, float_bits(k->scale));
    op(w, OP_MOV, 5, 0); // mov t0.w, l(0)
    dst(w, t0, 0x8);
    imm1(w, 0);
    op(w, OP_MOV, 5, 0); // mov t2.w, l(0)
    dst(w, t2, 0x8);
    imm1(w, 0);

    // the fade: 0 where a texel is 1 / reach pixels or smaller, 1 where it is scale / reach pixels or larger (log of
    // 0 is -inf: 1)
    op(w, OP_MUL, 7, 0); // mul t2.x, t2.x, t1.x
    dst(w, t2, 0x1);
    src(w, t2, swizzle(X, X, X, X));
    src(w, t1, swizzle(X, X, X, X));
    op(w, OP_MUL, 7, 0); // mul t2.x, t2.x, t1.x
    dst(w, t2, 0x1);
    src(w, t2, swizzle(X, X, X, X));
    src(w, t1, swizzle(X, X, X, X));
    op(w, OP_LOG, 5, 0); // log t2.x, t2.x
    dst(w, t2, 0x1);
    src(w, t2, swizzle(X, X, X, X));
    op(w, OP_MAD, 9, SATURATE); // mad_sat t2.x, t2.x, l(fade), l(fade_start)
    dst(w, t2, 0x1);
    src(w, t2, swizzle(X, X, X, X));
    imm1(w, float_bits(k->fade));
    imm1(w, float_bits(k->fade_start));
    if (k->strength != 1.0f) {
        op(w, OP_MUL, 7, 0); // mul t2.x, t2.x, l(strength)
        dst(w, t2, 0x1);
        src(w, t2, swizzle(X, X, X, X));
        imm1(w, float_bits(k->strength));
    }
    op(w, OP_LT, 7, 0); // lt t2.y, l(0), t2.x
    dst(w, t2, 0x2);
    imm1(w, 0);
    src(w, t2, swizzle(X, X, X, X));

    // the detail's coordinates
    op(w, OP_DP2, 10, 0); // dp2 t0.x, coord, l(a, -b, 0, 0)
    dst(w, t0, 0x1);
    src(w, r->coord, coord);
    imm4(w, k->matrix_a, -k->matrix_b, 0.0f, 0.0f);
    op(w, OP_DP2, 10, 0); // dp2 t0.y, coord, l(b, a, 0, 0)
    dst(w, t0, 0x2);
    src(w, r->coord, coord);
    imm4(w, k->matrix_b, k->matrix_a, 0.0f, 0.0f);
}

/// For `show`: after a colour read, adds green everywhere and the fade times the strength as red. SHOW_TOKENS tokens.
///
/// @param w   The writer.
/// @param r   The colour read.
/// @param t0  The first added temporary, as for write_setup.
static void write_show(Writer* w, const Read* r, const uint32_t t0) {
    const uint32_t t2 = t0 + 2;
    op(w, OP_ADD, 7, 0); // add r[dest].x, r[dest].x, t2.x
    dst(w, r->dest, 0x1);
    src(w, r->dest, swizzle(X, X, X, X));
    src(w, t2, swizzle(X, X, X, X));
    op(w, OP_ADD, 7, 0); // add r[dest].y, r[dest].y, l(0.25)
    dst(w, r->dest, 0x2);
    src(w, r->dest, swizzle(Y, Y, Y, Y));
    imm1(w, float_bits(0.25f));
}

/// Writes what goes after a read: where the fade is above 0, the fine read less the blurred one, times the fade and
/// the strength (t2.x), added to what the read got (`added_mask` of it); a normal's y and w turned back first, as the
/// detail's coordinates are turned. Elsewhere, most of the screen, nothing more is read. At most DETAIL_TOKENS tokens.
///
/// @param w           The writer.
/// @param r           The read.
/// @param t0          The first added temporary, as for write_setup.
/// @param added_mask  The components of the read's destination the detail is added to: rgb, or a normal's y and w.
/// @param normal      Whether it is a normal map's read.
/// @param k           The constants.
static void write_detail(Writer* w, const Read* r, const uint32_t t0, const uint32_t added_mask, const bool normal,
                         const Constants* k) {
    const uint32_t t1 = t0 + 1;
    const uint32_t t2 = t0 + 2;
    const uint32_t t3 = t0 + 3;
    op(w, OP_IF, 3, IF_NONZERO); // if_nz t2.y
    src_scalar(w, t2, Y);
    op(w, OP_SAMPLE_D, 13, 0); // sample_d t1, t0.xy, t[n], s[n], t0.zw, t0.wz
    dst(w, t1, 0xf);
    src(w, t0, swizzle(X, Y, X, X));
    put_all(w, r->texture, 2);
    put_all(w, r->sampler, 2);
    src(w, t0, swizzle(Z, W, Z, Z));
    src(w, t0, swizzle(W, Z, W, W));
    op(w, OP_SAMPLE_D, 13, 0); // sample_d t3, t0.xy, t[n], s[n], t2.zw, t2.wz
    dst(w, t3, 0xf);
    src(w, t0, swizzle(X, Y, X, X));
    put_all(w, r->texture, 2);
    put_all(w, r->sampler, 2);
    src(w, t2, swizzle(Z, W, Z, Z));
    src(w, t2, swizzle(W, Z, W, W));
    op(w, OP_ADD, 8, 0); // add t1, t1, -t3
    dst(w, t1, 0xf);
    src(w, t1, XYZW);
    src_negated(w, t3, XYZW);
    uint32_t added = t1;
    if (normal) {
        op(w, OP_DP2, 10, 0); // dp2 t3.y, t1.yw, l(cos, sin, 0, 0)
        dst(w, t3, 0x2);
        src(w, t1, swizzle(Y, W, Y, Y));
        imm4(w, k->turn_cos, k->turn_sin, 0.0f, 0.0f);
        op(w, OP_DP2, 10, 0); // dp2 t3.w, t1.wy, l(cos, -sin, 0, 0)
        dst(w, t3, 0x8);
        src(w, t1, swizzle(W, Y, W, W));
        imm4(w, k->turn_cos, -k->turn_sin, 0.0f, 0.0f);
        added = t3;
    }
    op(w, OP_MAD, 9, 0); // mad r[dest].mask, added, t2.x, r[dest]
    dst(w, r->dest, added_mask);
    src(w, added, XYZW);
    src(w, t2, swizzle(X, X, X, X));
    src(w, r->dest, XYZW);
    op(w, OP_ENDIF, 1, 0);
}

// ---------------------------------------------------------------------------------------------------------------
// which reads matter

/// What one operand does to a temporary register's components, a bit each (bit 0 x to bit 3 w).
typedef struct {
    bool temp; // it is the register asked about
    bool written; // as a destination; else as a source
    uint32_t components;
    size_t length; // in tokens
} Use;

/// Reads one operand.
///
/// @param code   Its first token, which need not be aligned.
/// @param count  How many tokens there are from there to the instruction's end.
/// @param reg    The temporary register asked about.
/// @param use    Receives what it does.
/// @return false if it is a form this does not know, or runs past the end.
static bool read_operand(const uint8_t* code, const size_t count, const uint32_t reg, Use* use) {
    const uint32_t token = read32(code);
    const uint32_t components = token & 3; // how many: 0, 1, or 2 for four
    const uint32_t mode = token >> 2 & 3; // of four: 0 a mask, 1 a swizzle, 2 one of them
    const uint32_t type = token >> 12 & 0xff; // 0: a temporary, 4: an immediate
    const uint32_t indices = token >> 20 & 3;
    size_t length = 1;
    for (uint32_t extended = token; extended >> 31; length++) {
        if (length >= count) {
            return false;
        }
        extended = read32(code + 4 * length);
    }
    const size_t index_at = length;
    if (type == 4) {
        length += components == 2 ? 4 : components;
    }
    else {
        for (uint32_t i = 0; i < indices; i++) {
            if (i > 1 || (token >> (22 + 3 * i) & 7) != 0) {
                return false; // not a plain number
            }
            length++;
        }
    }
    if (length > count) {
        return false;
    }
    use->length = length;
    use->temp = type == 0 && indices == 1 && components == 2 && read32(code + 4 * index_at) == reg;
    use->written = mode == 0;
    use->components = 0;
    if (mode == 0) {
        use->components = token >> 4 & 0xf;
    }
    else if (mode == 1) {
        for (uint32_t i = 0; i < 4; i++) {
            use->components |= 1u << (token >> (4 + 2 * i) & 3); // the ones the instruction ignores repeat others
        }
    }
    else {
        use->components = 1u << (token >> 4 & 3);
    }
    return true;
}

/// Whether components of a register are read before all of them are written again or the shader ends. Some variants
/// read a layer's normal map first for its height alone, to move the ground's coordinates by: grain in its other
/// components would show nowhere.
///
/// @param code   The chunk's code.
/// @param count  How many tokens it has.
/// @param at     The instruction to start from.
/// @param reg    The temporary register.
/// @param mask   The components, a bit each.
/// @return true if one is, or may be (flow control, or a form this does not know).
static bool used_later(const uint8_t* code, const size_t count, size_t at, const uint32_t reg, uint32_t mask) {
    while (at < count && mask) {
        const uint32_t token = read32(code + 4 * at);
        const uint32_t opcode = token & 0x7ff;
        const size_t length = token >> 24 & 0x7f;
        if (opcode == OP_RET) {
            return false;
        }
        if (opcode == OP_IF || opcode == OP_CUSTOMDATA || token >> 31 || length == 0 || length > count - at) {
            return true;
        }
        uint32_t written = 0;
        for (size_t i = 1; i < length;) {
            Use use;
            if (!read_operand(code + 4 * (at + i), length - i, reg, &use)) {
                return true;
            }
            if (use.temp && !use.written && (use.components & mask)) {
                return true;
            }
            written |= use.temp && use.written ? use.components : 0;
            i += use.length;
        }
        mask &= ~written;
        at += length;
    }
    return false;
}

/// The input's size plus room for the instructions added around every texture read it could hold.
size_t wsmod_land_patch_max_size(const size_t size) {
    // a read is 9 tokens, so a shader of `size` bytes has fewer than size / 36 of them
    return size + (size / 36 + 1) * TOKENS_PER_READ * 4;
}

/// Rewrites the code of the SHDR chunk into `w`: the version, the length (written last), dcl_temps raised by
/// ADDED_TEMPS, and each layer read of t0-t7 with the setup before it (unless the last instruction was a read that
/// set it up for the same coordinates) and the detail after it; every other instruction as it was.
///
/// @param code    The chunk's code, which need not be aligned.
/// @param count   How many tokens it has; its own length token must agree.
/// @param detail  How the detail is added.
/// @param w       The writer.
/// @param reads   Receives how many reads got detail.
/// @return false if the code is not as expected, `w` is too small, or no read got detail.
static bool patch_code(const uint8_t* code, const size_t count, const WSModLandDetail* detail, Writer* w,
                       uint32_t* reads) {
    if (count < 2 || read32(code + 4) != count) {
        return false;
    }
    const double a = round(detail->scale);
    const double b = fmax(1.0, round(detail->scale / 3.0));
    const double scale = sqrt(a * a + b * b);
    const Constants k = {
            .fade = (float)(-0.5 / log2(scale)),
            .fade_start = (float)(log2(detail->reach) / log2(scale)),
            .strength = detail->strength,
            .scale = (float)scale,
            .matrix_a = (float)a,
            .matrix_b = (float)b,
            .turn_cos = (float)(a / scale),
            .turn_sin = (float)(b / scale),
        };
    put(w, read32(code)); // the version
    put(w, 0); // the length, written at the end
    uint32_t first_added = UINT32_MAX;
    *reads = 0;
    // the setup in the added temporaries is for these coordinates while set: the last instruction was a read with
    // detail from them, and it did not overwrite them
    bool setup_valid = false;
    uint32_t setup_coord[2] = {};
    for (size_t i = 2; i < count;) {
        const uint32_t token = read32(code + 4 * i);
        const uint32_t opcode = token & 0x7ff;
        size_t length = token >> 24 & 0x7f;
        if (opcode == OP_CUSTOMDATA) {
            if (i + 1 >= count) {
                return false;
            }
            length = read32(code + 4 * (i + 1));
        }
        if (length == 0 || length > count - i) {
            return false;
        }
        uint32_t t[9]; // the instruction's first tokens
        const size_t known = length < 9 ? length : 9;
        for (size_t j = 0; j < known; j++) {
            t[j] = read32(code + 4 * (i + j));
        }
        if (opcode == OP_DCL_TEMPS && length == 2) {
            first_added = t[1];
            put(w, token);
            put(w, t[1] + ADDED_TEMPS);
            i += length;
            continue;
        }
        // every read in LandPS is nine tokens with no extended opcode; a layer's (t0-t7) is from a temporary into a
        // temporary. Anything else is a variant this does not know.
        if (opcode == OP_SAMPLE && (length != 9 || token >> 31 || t[5] != TEXTURE_OPERAND)) {
            return false;
        }
        if (opcode == OP_SAMPLE && t[6] < 8) {
            Read r;
            if (first_added == UINT32_MAX || !plain_read(t, &r)) {
                return false;
            }
            const bool colour = t[6] < 4;
            const uint32_t added_mask = (colour ? 0x7u : 0xau) & r.mask; // rgb; or the normal's y and w
            if ((colour || detail->normals) && used_later(code, count, i + length, r.dest, added_mask)) {
                if (!setup_valid || setup_coord[0] != t[3] || setup_coord[1] != t[4]) {
                    write_setup(w, &r, first_added, &k);
                }
                put_all(w, t, 9); // the game's read, as it was
                write_detail(w, &r, first_added, added_mask, !colour, &k);
                if (detail->show && colour) {
                    write_show(w, &r, first_added);
                }
                setup_valid = r.dest != r.coord;
                setup_coord[0] = t[3];
                setup_coord[1] = t[4];
                (*reads)++;
                i += length;
                continue;
            }
        }
        setup_valid = false;
        for (size_t j = 0; j < length; j++) {
            put(w, read32(code + 4 * (i + j)));
        }
        i += length;
    }
    if (w->full) {
        return false;
    }
    w->tokens[1] = (uint32_t)w->count;
    return *reads > 0;
}

/// Copies the container chunk by chunk, rewrites the SHDR chunk's code with the reads patched (patch_code), fixes
/// the sizes and offsets that grew, and seals the checksum again (Windows refuses a shader whose checksum does
/// not match).
size_t wsmod_land_patch(const void* bytecode, const size_t size, const WSModLandDetail* detail, uint8_t* out,
                        const size_t out_size, uint32_t* reads) {
    uint32_t read_count = 0;
    if (reads) {
        *reads = 0;
    }
    if (!wsmod_land_patch_is_land(bytecode, size) || !(detail->scale >= 2.0f) || !(detail->reach >= 1.0f) ||
        out_size < size) {
        return 0;
    }
    const uint8_t* in = bytecode;
    const uint32_t total = read32(in + 24);
    const uint32_t chunk_count = read32(in + 28);
    const size_t table_end = WSMOD_DXBC_HEADER_SIZE + 4 * (size_t)chunk_count;

    // the header and chunk table first (offsets fixed below), then each chunk; SHDR's code is rewritten
    memcpy(out, in, table_end);
    size_t at = table_end;
    bool patched = false;
    for (uint32_t i = 0; i < chunk_count; i++) {
        const uint32_t offset = read32(in + WSMOD_DXBC_HEADER_SIZE + 4 * i);
        const uint32_t chunk_size = read32(in + offset + 4);
        if (offset + 8 + (size_t)chunk_size > total || at + 8 > out_size) {
            return 0;
        }
        const uint32_t new_offset = (uint32_t)at;
        memcpy(out + WSMOD_DXBC_HEADER_SIZE + 4 * i, &new_offset, 4);
        memcpy(out + at, in + offset, 8);
        if (memcmp(in + offset, "SHDR", 4) == 0 && !patched) {
            if (chunk_size % 4 != 0 || (at + 8) % 4 != 0) {
                return 0;
            }
            Writer w = {.tokens = (uint32_t*)(void*)(out + at + 8), .capacity = (out_size - at - 8) / 4};
            if (!patch_code(in + offset + 8, chunk_size / 4, detail, &w, &read_count)) {
                return 0;
            }
            const uint32_t new_size = (uint32_t)(w.count * 4);
            memcpy(out + at + 4, &new_size, 4);
            at += 8 + new_size;
            patched = true;
            continue;
        }
        if (at + 8 + chunk_size > out_size) {
            return 0;
        }
        memcpy(out + at + 8, in + offset + 8, chunk_size);
        at += 8 + chunk_size;
    }
    if (!patched) {
        return 0;
    }
    const uint32_t new_total = (uint32_t)at;
    memcpy(out + 24, &new_total, 4);
    wsmod_dxbc_seal(out, at);
    if (reads) {
        *reads = read_count;
    }
    return at;
}
