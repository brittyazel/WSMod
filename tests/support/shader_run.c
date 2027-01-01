// shader_run.c - see shader_run.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shader_run.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// the compiler's file: a list of chunks, each a name, a length, and that many bytes
static constexpr size_t CHUNK_COUNT = 28;
static constexpr size_t CHUNK_PLACES = 32;
static constexpr size_t SIGNATURE_ENTRY = 24;
static constexpr uint32_t MOST_TEMPS = 64;
static constexpr uint32_t MOST_STEPS = 200000; ///< Of one run: a loop that does not end, else.
static constexpr uint32_t MOST_LOOPS = 8;
static constexpr uint32_t MOST_LISTS = 8; ///< Temporaries that are looked up by a number,
static constexpr uint32_t MOST_LISTED = 32; ///< and how many each has.

/// The instructions, by the compiler's numbers.
typedef enum {
    OP_ADD = 0, OP_AND = 1, OP_BREAK = 2, OP_BREAKC = 3, OP_DISCARD = 13, OP_DIV = 14, OP_DP2 = 15, OP_DP3 = 16,
    OP_DP4 = 17, OP_ELSE = 18, OP_ENDIF = 21, OP_ENDLOOP = 22, OP_EQ = 24, OP_EXP = 25, OP_FRC = 26, OP_FTOI = 27,
    OP_FTOU = 28, OP_GE = 29, OP_IADD = 30, OP_IF = 31, OP_IEQ = 32, OP_IGE = 33, OP_ILT = 34, OP_IMAD = 35,
    OP_IMAX = 36,
    OP_IMIN = 37, OP_IMUL = 38, OP_INE = 39, OP_INEG = 40, OP_ISHL = 41, OP_ISHR = 42, OP_ITOF = 43, OP_LD = 45,
    OP_LOG = 47, OP_LOOP = 48, OP_LT = 49, OP_MAD = 50, OP_MIN = 51, OP_MAX = 52, OP_CUSTOM = 53, OP_MOV = 54,
    OP_MOVC = 55, OP_MUL = 56, OP_NE = 57, OP_NOP = 58, OP_NOT = 59, OP_OR = 60, OP_RESINFO = 61, OP_RET = 62,
    OP_ROUND_NE = 64, OP_ROUND_NI = 65, OP_ROUND_PI = 66, OP_ROUND_Z = 67, OP_RSQ = 68,
    OP_SAMPLE = 69, OP_SAMPLE_C_LZ = 71, OP_SAMPLE_L = 72,
    OP_SAMPLE_B = 74, OP_SQRT = 75, OP_SINCOS = 77, OP_ULT = 79, OP_UGE = 80, OP_USHR = 85, OP_UTOF = 86,
    OP_FIRST_DECLARATION = 88,
    OP_LAST_DECLARATION = 106, OP_GATHER4 = 109, OP_BFI = 140,
    OP_FIRST_LATER_DECLARATION = 143, OP_LAST_LATER_DECLARATION = 162,
} Opcode;

/// Where an operand is.
typedef enum {
    IN_TEMP = 0, IN_INPUT = 1, IN_OUTPUT = 2, IN_LIST = 3,
    IN_NUMBERS = 4, IN_TEXTURE = 7, IN_BUFFER = 8, IN_TABLE = 9
} Place;

/// What is so, as a number.
static constexpr uint32_t YES = 0xffffffff;

/// Four numbers, as floats or as their bits.
typedef union {
    float f[4];
    int32_t i[4];
    uint32_t u[4];
} Four;

/// An operand as it is written.
typedef struct {
    Place place;
    uint32_t index[2];
    uint8_t from[4]; ///< Which of its numbers each is.
    uint8_t mask; ///< Of a target: which are written.
    bool negated;
    bool absolute;
    Four numbers;
} Operand;

/// A run.
typedef struct {
    const ShaderRunSetup* setup;
    ShaderRunResult* result;
    Four temps[MOST_TEMPS];
    Four lists[MOST_LISTS][MOST_LISTED];
    const uint32_t* table; ///< The shader's own numbers, four to a row; nullptr: it has none.
    uint32_t table_rows;
    const uint32_t* code;
    size_t count; ///< Of its words.
    bool failed;
} Run;

/// Reads a whole number.
static uint32_t word_at(const uint8_t* bytes, const size_t at) {
    uint32_t word;
    memcpy(&word, bytes + at, sizeof word);
    return word;
}

/// Finds a chunk.
///
/// @param bytecode  The shader.
/// @param size      Its size.
/// @param name      The chunk's name.
/// @param other     Another it can have.
/// @param length    Receives its length.
/// @return Its bytes, or nullptr.
static const uint8_t* chunk(const void* bytecode, const size_t size, const char* name, const char* other,
                            uint32_t* length) {
    const uint8_t* bytes = bytecode;
    const uint32_t count = word_at(bytes, CHUNK_COUNT);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t at = word_at(bytes, CHUNK_PLACES + i * 4u);
        if (at + 8 <= size && (memcmp(bytes + at, name, 4) == 0 || memcmp(bytes + at, other, 4) == 0)) {
            *length = word_at(bytes, at + 4);
            return bytes + at + 8;
        }
    }
    return nullptr;
}

/// By the list of them that the compiler writes.
int shader_run_input(const void* bytecode, const size_t size, const char* name, const uint32_t number, int* first) {
    uint32_t length;
    const uint8_t* list = chunk(bytecode, size, "ISGN", "ISG1", &length);
    const uint32_t count = list ? word_at(list, 0) : 0;
    for (uint32_t i = 0; i < count; i++) {
        const size_t entry = 8 + i * SIGNATURE_ENTRY;
        if (strcmp((const char*)list + word_at(list, entry), name) == 0 && word_at(list, entry + 4) == number) {
            if (first) {
                *first = __builtin_ctz(list[entry + 20]);
            }
            return (int)word_at(list, entry + 16);
        }
    }
    return -1;
}

/// Ends a run.
///
/// @param run     The run.
/// @param what    What it does not know.
/// @param number  Which.
static void fail(Run* run, const char* what, const uint32_t number) {
    if (!run->failed) {
        printf("shader_run: %s %u is not known\n", what, number);
    }
    run->failed = true;
}

static Four value_of(Run* run, const Operand* operand, bool whole);

/// Reads an operand.
///
/// @param run  The run.
/// @param at   Where it is; moved past it.
/// @return It.
static Operand read_operand(Run* run, size_t* at) {
    Operand operand = {};
    const uint32_t token = run->code[(*at)++];
    const uint32_t size = token & 3;
    const uint32_t selection = token >> 2 & 3;
    const uint32_t dimensions = token >> 20 & 3;
    operand.place = (Place)(token >> 12 & 255);
    operand.mask = size == 2 && selection == 0 ? (uint8_t)(token >> 4 & 15) : 1;
    for (uint32_t i = 0; i < 4; i++) {
        const uint32_t swizzle = token >> (4 + i * 2) & 3;
        const uint32_t one = token >> 4 & 3;
        operand.from[i] = (uint8_t)(size != 2 || selection == 0 ? i : selection == 1 ? swizzle : one);
    }
    if (token >> 31) {
        const uint32_t modifier = run->code[(*at)++] >> 6 & 255;
        operand.negated = (modifier & 1) != 0;
        operand.absolute = (modifier & 2) != 0;
    }
    if (operand.place == IN_NUMBERS) {
        for (uint32_t i = 0; i < 4; i++) {
            operand.numbers.u[i] = run->code[*at + (size == 2 ? i : 0)];
        }
        *at += size == 2 ? 4 : 1;
        return operand;
    }
    for (uint32_t i = 0; i < dimensions; i++) {
        const uint32_t kind = token >> (22 + i * 3) & 7; // 0: a number, 2: a register's, 3: both added up
        if ((kind != 0 && kind != 2 && kind != 3) || i >= 2) {
            fail(run, "an index of kind", kind);
            return operand;
        }
        operand.index[i] = kind != 2 ? run->code[(*at)++] : 0;
        if (kind != 0) {
            const Operand by = read_operand(run, at);
            operand.index[i] += value_of(run, &by, true).u[0];
        }
    }
    return operand;
}

/// What an operand has.
///
/// @param run      The run.
/// @param operand  The operand.
/// @param whole    Its numbers are whole ones: a sign is taken as theirs.
/// @return It.
static Four value_of(Run* run, const Operand* operand, const bool whole) {
    Four all = {};
    const uint32_t index = operand->index[0];
    switch (operand->place) {
    case IN_TEMP:
        all = run->temps[index % MOST_TEMPS];
        break;
    case IN_INPUT:
        memcpy(&all, run->setup->in[index % SHADER_RUN_VALUES], sizeof all);
        break;
    case IN_NUMBERS:
        all = operand->numbers;
        break;
    case IN_BUFFER:
        if (index < SHADER_RUN_BUFFERS && operand->index[1] < run->setup->buffer_rows[index]) {
            memcpy(&all, run->setup->buffers[index] + operand->index[1] * 4u, sizeof all);
        }
        break;
    case IN_LIST:
        all = run->lists[index % MOST_LISTS][operand->index[1] % MOST_LISTED];
        break;
    case IN_TABLE:
        if (index < run->table_rows) {
            memcpy(&all, run->table + index * 4u, sizeof all);
        }
        break;
    case IN_OUTPUT:
    case IN_TEXTURE:
    default:
        fail(run, "a value from place", operand->place);
        break;
    }
    Four value;
    for (uint32_t i = 0; i < 4; i++) {
        value.u[i] = all.u[operand->from[i]];
        if (whole) {
            value.i[i] = operand->negated ? (int32_t)(0u - value.u[i]) : value.i[i];
        }
        else {
            value.f[i] = operand->absolute ? fabsf(value.f[i]) : value.f[i];
            value.f[i] = operand->negated ? -value.f[i] : value.f[i];
        }
    }
    return value;
}

/// Writes what an instruction made.
///
/// @param run      The run.
/// @param operand  Where to.
/// @param value    It.
/// @param held     Hold it between 0 and 1.
static void write(Run* run, const Operand* operand, const Four* value, const bool held) {
    Four* to = nullptr;
    if (operand->place == IN_TEMP) {
        to = &run->temps[operand->index[0] % MOST_TEMPS];
    }
    else if (operand->place == IN_LIST) {
        to = &run->lists[operand->index[0] % MOST_LISTS][operand->index[1] % MOST_LISTED];
    }
    else if (operand->place == IN_OUTPUT) {
        to = (Four*)&run->result->out[operand->index[0] % SHADER_RUN_VALUES];
    }
    else if (operand->place != (Place)13) {
        // (13: nowhere)
        fail(run, "a target at place", operand->place);
    }
    for (uint32_t i = 0; to && i < 4; i++) {
        if (operand->mask >> i & 1) {
            to->f[i] = held ? fminf(fmaxf(value->f[i], 0.0f), 1.0f) : value->f[i]; // (no number becomes 0)
            to->u[i] = held ? to->u[i] : value->u[i];
        }
    }
}

/// What a texture has.
///
/// @param run      The run.
/// @param texture  The operand that names it.
/// @param at       Where.
/// @param pixel    That is a pixel.
/// @return It, with its numbers in the operand's order.
static Four look_up(const Run* run, const Operand* texture, const float at[3], const bool pixel) {
    Four seen = {};
    const uint32_t slot = texture->index[0] % SHADER_RUN_TEXTURES;
    const float* size = run->setup->sizes[slot];
    const bool outside = pixel && (at[0] < 0.0f || at[1] < 0.0f || at[0] >= size[0] || at[1] >= size[1]);
    if (run->setup->textures[slot] && !outside) {
        run->setup->textures[slot](at, pixel, seen.f);
    }
    Four turned;
    for (uint32_t i = 0; i < 4; i++) {
        turned.u[i] = seen.u[texture->from[i]];
    }
    return turned;
}

/// The first number of the four pixels around a place, from the lower left one on against the clock.
///
/// @param run      The run.
/// @param texture  The operand that names it.
/// @param at       Where.
/// @return They, in the operand's order.
static Four gather(const Run* run, const Operand* texture, const float at[3]) {
    static constexpr float ACROSS[4] = {0.0f, 1.0f, 1.0f, 0.0f};
    static constexpr float DOWN[4] = {1.0f, 1.0f, 0.0f, 0.0f};
    const float* size = run->setup->sizes[texture->index[0] % SHADER_RUN_TEXTURES];
    Operand first = *texture;
    memset(first.from, 0, sizeof first.from);
    Four seen = {};
    for (uint32_t i = 0; i < 4; i++) {
        const float x = floorf(at[0] * size[0] - 0.5f) + ACROSS[i];
        const float y = floorf(at[1] * size[1] - 0.5f) + DOWN[i];
        const float pixel[3] = {fminf(fmaxf(x, 0.0f), size[0] - 1.0f), fminf(fmaxf(y, 0.0f), size[1] - 1.0f), 0.0f};
        seen.f[i] = look_up(run, &first, pixel, true).f[0];
    }
    Four turned;
    for (uint32_t i = 0; i < 4; i++) {
        turned.u[i] = seen.u[texture->from[i]];
    }
    return turned;
}

/// The sum of the products of the first numbers.
static float dot(const Four* a, const Four* b, const int count) {
    float sum = 0.0f;
    for (int i = 0; i < count; i++) {
        sum += a->f[i] * b->f[i];
    }
    return sum;
}

/// A number brought to the nearest whole one; halfway between two the even one.
static float round_even(const float number) {
    return nearbyintf(number);
}

/// A whole number of a float, as far as there is one.
static int32_t to_int(const float number) {
    return isnan(number) ? 0 : (int32_t)fminf(fmaxf(number, -2147483648.0f), 2147483520.0f);
}

/// Works out one of an instruction's numbers, for those that do so one by one.
///
/// @param op     The instruction.
/// @param a      Its first operand's.
/// @param b      Its second's.
/// @param c      Its third's.
/// @param i      Which of the four.
/// @param out    Receives it.
/// @return False if the instruction is none of them.
static bool one_by_one(const Opcode op, const Four* a, const Four* b, const Four* c, const int i, Four* out) {
    const uint32_t shift = b->u[i] & 31;
    switch (op) {
    case OP_ADD: out->f[i] = a->f[i] + b->f[i];
        return true;
    case OP_MUL: out->f[i] = a->f[i] * b->f[i];
        return true;
    case OP_MAD: out->f[i] = a->f[i] * b->f[i] + c->f[i];
        return true;
    case OP_DIV: out->f[i] = a->f[i] / b->f[i];
        return true;
    case OP_MIN: out->f[i] = fminf(a->f[i], b->f[i]);
        return true;
    case OP_MAX: out->f[i] = fmaxf(a->f[i], b->f[i]);
        return true;
    case OP_FRC: out->f[i] = a->f[i] - floorf(a->f[i]);
        return true;
    case OP_EXP: out->f[i] = exp2f(a->f[i]);
        return true;
    case OP_LOG: out->f[i] = log2f(a->f[i]);
        return true;
    case OP_SQRT: out->f[i] = sqrtf(a->f[i]);
        return true;
    case OP_RSQ: out->f[i] = 1.0f / sqrtf(a->f[i]);
        return true;
    case OP_ROUND_NE: out->f[i] = round_even(a->f[i]);
        return true;
    case OP_ROUND_NI: out->f[i] = floorf(a->f[i]);
        return true;
    case OP_ROUND_PI: out->f[i] = ceilf(a->f[i]);
        return true;
    case OP_ROUND_Z: out->f[i] = truncf(a->f[i]);
        return true;
    case OP_ITOF: out->f[i] = (float)a->i[i];
        return true;
    case OP_UTOF: out->f[i] = (float)a->u[i];
        return true;
    case OP_FTOI: out->i[i] = to_int(a->f[i]);
        return true;
    case OP_FTOU: out->i[i] = to_int(fmaxf(a->f[i], 0.0f));
        return true;
    case OP_EQ: out->u[i] = a->f[i] == b->f[i] ? YES : 0;
        return true;
    case OP_NE: out->u[i] = a->f[i] != b->f[i] ? YES : 0;
        return true;
    case OP_LT: out->u[i] = a->f[i] < b->f[i] ? YES : 0;
        return true;
    case OP_GE: out->u[i] = a->f[i] >= b->f[i] ? YES : 0;
        return true;
    case OP_IEQ: out->u[i] = a->i[i] == b->i[i] ? YES : 0;
        return true;
    case OP_INE: out->u[i] = a->i[i] != b->i[i] ? YES : 0;
        return true;
    case OP_ILT: out->u[i] = a->i[i] < b->i[i] ? YES : 0;
        return true;
    case OP_IGE: out->u[i] = a->i[i] >= b->i[i] ? YES : 0;
        return true;
    case OP_ULT: out->u[i] = a->u[i] < b->u[i] ? YES : 0;
        return true;
    case OP_UGE: out->u[i] = a->u[i] >= b->u[i] ? YES : 0;
        return true;
    case OP_IADD: out->u[i] = a->u[i] + b->u[i];
        return true;
    case OP_IMAD: out->u[i] = a->u[i] * b->u[i] + c->u[i];
        return true;
    case OP_IMAX: out->i[i] = a->i[i] > b->i[i] ? a->i[i] : b->i[i];
        return true;
    case OP_IMIN: out->i[i] = a->i[i] < b->i[i] ? a->i[i] : b->i[i];
        return true;
    case OP_INEG: out->u[i] = 0u - a->u[i];
        return true;
    case OP_ISHL: out->u[i] = a->u[i] << shift;
        return true;
    case OP_ISHR: out->i[i] = a->i[i] >> shift;
        return true;
    case OP_USHR: out->u[i] = a->u[i] >> shift;
        return true;
    case OP_AND: out->u[i] = a->u[i] & b->u[i];
        return true;
    case OP_OR: out->u[i] = a->u[i] | b->u[i];
        return true;
    case OP_NOT: out->u[i] = ~a->u[i];
        return true;
    case OP_MOV: out->u[i] = a->u[i];
        return true;
    case OP_MOVC: out->u[i] = a->u[i] != 0 ? b->u[i] : c->u[i];
        return true;
    default: return false;
    }
}

/// Whether an instruction's numbers are whole ones.
static bool is_whole(const Opcode op) {
    return (op >= OP_IADD && op <= OP_ITOF && op != OP_IF) || op == OP_ULT || op == OP_UGE || op == OP_USHR ||
        op == OP_UTOF || op == OP_AND || op == OP_OR || op == OP_NOT || op == OP_LD ||
        op == OP_BFI;
}

/// How many operands an instruction has after its target.
static int operands_of(const Opcode op) {
    switch (op) {
    case OP_MAD:
    case OP_MOVC:
    case OP_IMAD:
    case OP_SAMPLE:
        return 3;
    case OP_GATHER4:
        return 3;
    case OP_SAMPLE_L:
    case OP_SAMPLE_B:
    case OP_SAMPLE_C_LZ:
    case OP_BFI:
        return 4;
    case OP_FRC:
    case OP_EXP:
    case OP_LOG:
    case OP_SQRT:
    case OP_RSQ:
    case OP_ROUND_NE:
    case OP_ROUND_NI:
    case OP_ROUND_PI:
    case OP_ROUND_Z:
    case OP_ITOF:
    case OP_UTOF:
    case OP_FTOI:
    case OP_FTOU:
    case OP_INEG:
    case OP_NOT:
    case OP_MOV:
    case OP_SINCOS:
        return 1;
    default:
        return 2;
    }
}

/// How long an instruction is, in words.
static size_t length_at(const Run* run, const size_t at) {
    const uint32_t token = run->code[at];
    const size_t length = (token & 0x7ff) == OP_CUSTOM ? run->code[at + 1] : token >> 24 & 127;
    return length > 0 ? length : 1;
}

/// Goes past a part that is not run.
///
/// @param run   The run.
/// @param at    Just behind what opened it.
/// @param half  An `else` of the same `if` ends it too.
/// @param loop  It is a loop's.
/// @return Just behind what ends it.
static size_t skip(const Run* run, size_t at, const bool half, const bool loop) {
    int depth = 0;
    while (at < run->count) {
        const Opcode op = (Opcode)(run->code[at] & 0x7ff);
        at += length_at(run, at);
        const bool opens = loop ? op == OP_LOOP : op == OP_IF;
        const bool closes = loop ? op == OP_ENDLOOP : op == OP_ENDIF;
        if (depth == 0 && (closes || (half && op == OP_ELSE))) {
            break;
        }
        depth += opens ? 1 : closes ? -1 : 0;
    }
    return at;
}

/// Runs an instruction that only makes numbers.
///
/// @param run    The run.
/// @param op     It.
/// @param token  Its first word.
/// @param at     Where its operands are.
/// @param shift  How many pixels to the side and down it looks a pixel up.
static void work_out(Run* run, const Opcode op, const uint32_t token, size_t at, const int32_t shift[2]) {
    const Operand target = read_operand(run, &at);
    Operand second = {};
    if (op == OP_IMUL || op == OP_SINCOS) {
        second = read_operand(run, &at); // the first has the upper half, or the sine
    }
    Four values[4] = {};
    Operand operands[4] = {};
    const int count = operands_of(op);
    const bool reads_texture = op == OP_LD || op == OP_RESINFO || op == OP_SAMPLE || op == OP_SAMPLE_L ||
        op == OP_SAMPLE_B || op == OP_SAMPLE_C_LZ || op == OP_GATHER4;
    for (int i = 0; i < count; i++) {
        operands[i] = read_operand(run, &at);
        const Place place = operands[i].place;
        const bool may_name = reads_texture && (i == 1 || i == 2);
        const bool names = may_name && place >= (Place)6 && place <= IN_TEXTURE; // (6: how a texture is read)
        if (!names) {
            values[i] = value_of(run, &operands[i], is_whole(op));
        }
    }
    Four made = {};
    if (op == OP_DP2 || op == OP_DP3 || op == OP_DP4) {
        const float sum = dot(&values[0], &values[1], op == OP_DP2 ? 2 : op == OP_DP3 ? 3 : 4);
        made = (Four){.f = {sum, sum, sum, sum}};
    }
    else if (op == OP_LD) {
        const float pixel[3] = {(float)(values[0].i[0] + shift[0]), (float)(values[0].i[1] + shift[1]), 0.0f};
        made = look_up(run, &operands[1], pixel, true);
    }
    else if (op == OP_SAMPLE || op == OP_SAMPLE_L || op == OP_SAMPLE_B) {
        made = look_up(run, &operands[1], values[0].f, false);
    }
    else if (op == OP_SAMPLE_C_LZ) {
        // lit where nothing is nearer
        const float lit = values[3].f[0] <= look_up(run, &operands[1], values[0].f, false).f[0] ? 1.0f : 0.0f;
        made = (Four){.f = {lit, lit, lit, lit}};
    }
    else if (op == OP_GATHER4) {
        made = gather(run, &operands[1], values[0].f);
    }
    else if (op == OP_RESINFO) {
        const float* size = run->setup->sizes[operands[1].index[0] % SHADER_RUN_TEXTURES];
        const Four all = {.f = {size[0], size[1], 0.0f, 1.0f}};
        const bool whole = (token >> 11 & 3) == 2;
        for (int i = 0; i < 4; i++) {
            const float number = all.f[operands[1].from[i]];
            made.u[i] = whole ? (uint32_t)number : (const Four){.f = {number}}.u[0];
        }
    }
    else if (op == OP_BFI) {
        // some bits of the last are those of the third
        for (int i = 0; i < 4; i++) {
            const uint32_t place = values[1].u[i] & 31;
            const uint32_t bits = ((1u << (values[0].u[i] & 31)) - 1) << place;
            made.u[i] = (values[2].u[i] << place & bits) | (values[3].u[i] & ~bits);
        }
    }
    else if (op == OP_SINCOS) {
        Four cosines;
        for (int i = 0; i < 4; i++) {
            made.f[i] = sinf(values[0].f[i]);
            cosines.f[i] = cosf(values[0].f[i]);
        }
        write(run, &second, &cosines, false);
    }
    else if (op == OP_IMUL) {
        for (int i = 0; i < 4; i++) {
            made.u[i] = values[0].u[i] * values[1].u[i];
        }
        write(run, &second, &made, false);
        return;
    }
    else {
        for (int i = 0; i < 4; i++) {
            if (!one_by_one(op, &values[0], &values[1], &values[2], i, &made)) {
                fail(run, "instruction", op);
                return;
            }
        }
    }
    write(run, &target, &made, (token >> 13 & 1) != 0);
}

/// Whether what an instruction that goes on under a condition asks for is so.
///
/// @param run    The run.
/// @param token  Its first word, which says whether it asks for a 0.
/// @param at     Where its operand is.
/// @return True if so.
static bool is_so(Run* run, const uint32_t token, size_t at) {
    const Operand operand = read_operand(run, &at);
    const bool set = value_of(run, &operand, true).u[0] != 0;
    return set == ((token >> 18 & 1) != 0);
}

/// Instruction by instruction.
bool shader_run(const void* bytecode, const size_t size, const ShaderRunSetup* setup, ShaderRunResult* result) {
    uint32_t length;
    const uint8_t* bytes = chunk(bytecode, size, "SHDR", "SHEX", &length);
    memset(result, 0, sizeof *result);
    static uint32_t code[1 << 15]; // the bytes of the file are not aligned
    if (!bytes || length > sizeof code) {
        printf("shader_run: no shader\n");
        return false;
    }
    memcpy(code, bytes, length);
    static Run run;
    run = (Run){.setup = setup, .result = result, .code = code, .count = code[1]};
    size_t loops[MOST_LOOPS];
    size_t depth = 0;
    size_t at = 2;
    for (uint32_t steps = 0; at < run.count && !run.failed; steps++) {
        const uint32_t token = code[at];
        const Opcode op = (Opcode)(token & 0x7ff);
        const size_t next = at + length_at(&run, at);
        size_t operands = at + 1;
        int32_t shift[2] = {};
        for (uint32_t more = token; more >> 31 && op != OP_CUSTOM; operands++) {
            more = code[operands];
            if ((more & 63) == 1) {
                // how far from the place it looks: four bits each, with a sign
                shift[0] = (int32_t)(more << 19) >> 28;
                shift[1] = (int32_t)(more << 15) >> 28;
            }
        }
        if (op == OP_CUSTOM && token >> 11 == 3) {
            run.table = &code[at + 2];
            run.table_rows = (code[at + 1] - 2) / 4;
        }
        at = next;
        if (steps > MOST_STEPS) {
            fail(&run, "the end of a loop after steps", steps);
        }
        else if (op == OP_RET) {
            break;
        }
        else if (op == OP_IF) {
            at = is_so(&run, token, operands) ? next : skip(&run, next, true, false);
        }
        else if (op == OP_ELSE) {
            at = skip(&run, next, false, false);
        }
        else if (op == OP_LOOP) {
            if (depth == MOST_LOOPS) {
                fail(&run, "a loop in loops", MOST_LOOPS);
                break;
            }
            loops[depth++] = next;
        }
        else if (op == OP_ENDLOOP && depth > 0) {
            at = loops[depth - 1];
        }
        else if (op == OP_BREAK || op == OP_BREAKC) {
            if (op == OP_BREAK || is_so(&run, token, operands)) {
                at = skip(&run, next, false, true);
                depth -= depth > 0 ? 1 : 0;
            }
        }
        else if (op == OP_DISCARD) {
            if (is_so(&run, token, operands)) {
                result->discarded = true;
                break;
            }
        }
        else if (op != OP_ENDIF && op != OP_NOP && op != OP_CUSTOM &&
            !(op >= OP_FIRST_DECLARATION && op <= OP_LAST_DECLARATION) &&
            !(op >= OP_FIRST_LATER_DECLARATION && op <= OP_LAST_LATER_DECLARATION)) {
            work_out(&run, op, token, operands, shift);
        }
    }
    return !run.failed;
}
