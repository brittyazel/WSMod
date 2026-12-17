// manifest.c - the byte-patch manifest parser
//
// Implements wsmod_manifest_parse for wsmod/patches.ini (format in manifest.h). Pure C, so it is
// unit-tested on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "manifest.h"

#include "../utils/text.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static constexpr int MAX_LINE = 512;

// Parsing state for the [patch ...] block currently being read.
typedef struct {
    WSModPatch patch;
    bool has_address;
    bool has_expect;
    bool has_write;
    unsigned start_line;
} Block;

/// Writes the message "line N: what: detail" into `err`.
///
/// @param err     Receives the message.
/// @param size    Size of `err`, in bytes.
/// @param line    The line number the problem is on.
/// @param what    What is wrong.
/// @param detail  The offending text, or nullptr for none.
static void fail(char* err, const size_t size, const unsigned line, const char* what, const char* detail) {
    snprintf(err, size, "line %u: %s%s%s", line, what, detail ? ": " : "", detail ? detail : "");
}

/// Reads a number written in decimal, 0x-hex or 0-octal.
///
/// @param text  The text to read.
/// @param out   Receives the number.
/// @return False unless the whole text is a number.
static bool parse_number(const char* text, uint64_t* out) {
    char* end;
    if (*text == '\0') {
        return false;
    }
    *out = strtoull(text, &end, 0);
    return *end == '\0';
}

/// Reads a yes/no value: yes/true/1 or no/false/0.
///
/// @param text  The text to read.
/// @param out   Receives the value.
/// @return False if the text is none of those.
static bool parse_bool(const char* text, bool* out) {
    if (!strcmp(text, "yes") || !strcmp(text, "true") || !strcmp(text, "1")) {
        *out = true;
        return true;
    }
    if (!strcmp(text, "no") || !strcmp(text, "false") || !strcmp(text, "0")) {
        *out = false;
        return true;
    }
    return false;
}

/// Checks a finished block (address, `expect` and `write` present, same length, no wildcards in
/// `write`) and appends it to the manifest.
///
/// @param block     The finished block.
/// @param out       The manifest to append to.
/// @param err       Receives a one-line message on failure.
/// @param err_size  Size of `err`, in bytes.
/// @return False if the block is incomplete or invalid, or the manifest is full.
static bool finish_block(const Block* block, WSModManifest* out, char* err, const size_t err_size) {
    const char* missing = nullptr;
    if (!block->has_address) {
        missing = "needs 'va' or 'rva'";
    }
    else if (!block->has_expect) {
        missing = "needs 'expect'";
    }
    else if (!block->has_write) {
        missing = "needs 'write'";
    }
    if (missing) {
        fail(err, err_size, block->start_line, block->patch.name, missing);
        return false;
    }

    if (block->patch.expect.len != block->patch.write.len) {
        fail(err, err_size, block->start_line, block->patch.name, "'expect' and 'write' must have the same length");
        return false;
    }
    if (!wsmod_byte_pattern_is_concrete(&block->patch.write)) {
        fail(err, err_size, block->start_line, block->patch.name, "'write' must not contain ??");
        return false;
    }
    if (out->count == WSMOD_MAX_PATCHES) {
        fail(err, err_size, block->start_line, "too many patches", nullptr);
        return false;
    }
    out->patches[out->count++] = block->patch;
    return true;
}

/// Reads a "[patch NAME]" line and starts a new block with defaults (enabled).
///
/// @param inner     The text inside the brackets.
/// @param block     Receives the new block.
/// @param line      The line number, for messages.
/// @param err       Receives a one-line message on failure.
/// @param err_size  Size of `err`, in bytes.
/// @return False if the section is not a patch or has no valid name.
static bool parse_header(char* inner, Block* block, const unsigned line, char* err, const size_t err_size) {
    memset(block, 0, sizeof *block);
    block->start_line = line;
    block->patch.enabled = true;

    const bool is_patch = strncmp(inner, "patch", 5) == 0 && (inner[5] == '\0' || isspace((unsigned char)inner[5]));
    if (!is_patch) {
        fail(err, err_size, line, "unknown section (expected [patch NAME])", inner);
        return false;
    }
    const char* name = wsmod_text_trim(inner + 5);
    if (*name == '\0' || strlen(name) >= WSMOD_MAX_NAME) {
        fail(err, err_size, line, "patch needs a name of 1..63 characters", nullptr);
        return false;
    }
    strcpy(block->patch.name, name);
    return true;
}

/// Applies one "key = value" line to the current block: va/rva (one address; a va is converted to an
/// offset), expect, write, enabled. Unknown keys are errors, which catches typos.
///
/// @param block     The current block.
/// @param key       The key.
/// @param value     The value.
/// @param line      The line number, for messages.
/// @param err       Receives a one-line message on failure.
/// @param err_size  Size of `err`, in bytes.
/// @return False if the key is unknown or the value is invalid.
static bool parse_key(Block* block, const char* key, const char* value, const unsigned line, char* err,
                      const size_t err_size) {
    uint64_t number;

    if (!strcmp(key, "va") || !strcmp(key, "rva")) {
        if (block->has_address) {
            fail(err, err_size, line, "give only one of 'va' / 'rva'", nullptr);
            return false;
        }
        if (!parse_number(value, &number)) {
            fail(err, err_size, line, "bad number", value);
            return false;
        }
        if (!strcmp(key, "va")) {
            if (number < WSMOD_PREFERRED_BASE) {
                fail(err, err_size, line, "'va' is below the image base", value);
                return false;
            }
            number -= WSMOD_PREFERRED_BASE;
        }
        if (number > 0xFFFFFFFFull) {
            fail(err, err_size, line, "address out of range", value);
            return false;
        }
        block->patch.rva = (uint32_t)number;
        block->has_address = true;
    }
    else if (!strcmp(key, "expect")) {
        if (!wsmod_byte_pattern_parse(value, &block->patch.expect)) {
            fail(err, err_size, line, "bad byte pattern", value);
            return false;
        }
        block->has_expect = true;
    }
    else if (!strcmp(key, "write")) {
        if (!wsmod_byte_pattern_parse(value, &block->patch.write)) {
            fail(err, err_size, line, "bad byte pattern", value);
            return false;
        }
        block->has_write = true;
    }
    else if (!strcmp(key, "enabled")) {
        if (!parse_bool(value, &block->patch.enabled)) {
            fail(err, err_size, line, "expected yes/no", value);
            return false;
        }
    }
    else {
        fail(err, err_size, line, "unknown key", key);
        return false;
    }
    return true;
}

/// Parses the text line by line into patch blocks (skipping comments and blank lines) and checks each block as
/// it closes.
bool wsmod_manifest_parse(const char* text, WSModManifest* out, char* err, const size_t err_size) {
    Block block;
    bool in_block = false;
    unsigned line_no = 0;
    const char* p = text;

    out->count = 0;
    err[0] = '\0';

    while (*p) {
        char line[MAX_LINE];
        const size_t n = strcspn(p, "\n");
        line_no++;
        if (n >= sizeof line) {
            fail(err, err_size, line_no, "line too long", nullptr);
            return false;
        }
        memcpy(line, p, n);
        line[n] = '\0';
        p += n + (p[n] == '\n');

        wsmod_text_strip_comment(line);
        char* s = wsmod_text_trim(line);
        if (*s == '\0') {
            continue;
        }

        if (*s == '[') {
            char* close = strchr(s, ']');
            if (!close || close[1] != '\0') {
                fail(err, err_size, line_no, "malformed section header", s);
                return false;
            }
            *close = '\0';
            if (in_block && !finish_block(&block, out, err, err_size)) {
                return false;
            }
            if (!parse_header(wsmod_text_trim(s + 1), &block, line_no, err, err_size)) {
                return false;
            }
            in_block = true;
            continue;
        }

        char* eq = strchr(s, '=');
        if (!eq) {
            fail(err, err_size, line_no, "expected key = value", s);
            return false;
        }
        if (!in_block) {
            fail(err, err_size, line_no, "key outside a [patch] block", s);
            return false;
        }
        *eq = '\0';
        if (!parse_key(&block, wsmod_text_trim(s), wsmod_text_trim(eq + 1), line_no, err, err_size)) {
            return false;
        }
    }

    return !in_block || finish_block(&block, out, err, err_size);
}
