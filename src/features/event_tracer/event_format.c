// event_format.c - the text form of a Lua event's arguments
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "event_format.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static constexpr size_t MAX_STRING_CHARS = 64; // a longer string is cut and marked with "..."
static constexpr uint64_t PAGE_SIZE = 4096;
// reads never cross a page boundary, so one unmapped page cannot fail a read

// the Visual C++ 2012 std::wstring: 16 bytes of inline buffer or a pointer, then size, then capacity
static constexpr size_t WSTRING_BYTES = 32;
static constexpr size_t WSTRING_SIZE_OFFSET = 16;
static constexpr size_t WSTRING_CAPACITY_OFFSET = 24;
static constexpr uint64_t WSTRING_INLINE_CAPACITY = 7;

/// A write position in the output buffer; text that does not fit is dropped, never overflowing.
typedef struct {
    char* out;
    size_t size;
    size_t length;
} Output;

/// Appends printf-style text to `output`, cutting it if it does not fit.
///
/// @param output  Where to append.
/// @param format  A printf-style format string.
__attribute__((format(printf, 2, 3))) static void append(Output* output, const char* format, ...) {
    if (output->length + 1 >= output->size) {
        return;
    }
    va_list arguments;
    va_start(arguments, format);
    const int written = vsnprintf(output->out + output->length, output->size - output->length, format, arguments);
    va_end(arguments);
    if (written < 0) {
        return;
    }
    const size_t room = output->size - output->length - 1;
    output->length += (size_t)written < room ? (size_t)written : room;
}

/// Reads UTF-16 text starting at `address` into `text` (as 16-bit units) until a terminating zero or `capacity`
/// units, in chunks that stay inside one page.
///
/// @param read      Reads memory.
/// @param context   Passed to `read`.
/// @param address   Where the text starts.
/// @param text      Receives the units; at least `capacity` entries.
/// @param capacity  The most units to read.
/// @param length    Receives how many units were read, not counting a terminator.
/// @return False if not even the first unit could be read.
static bool read_wide(const WSModEventFormatReader read, void* context, const uint64_t address, uint16_t* text,
                      const size_t capacity, size_t* length) {
    size_t count = 0;
    while (count < capacity) {
        const uint64_t here = address + count * 2;
        uint64_t to_boundary = (PAGE_SIZE - (here % PAGE_SIZE)) / 2;
        if (to_boundary > capacity - count) {
            to_boundary = capacity - count;
        }
        if (!read(here, text + count, (size_t)to_boundary * 2, context)) {
            break;
        }
        for (size_t i = 0; i < to_boundary; i++) {
            if (text[count + i] == 0) {
                *length = count + i;
                return true;
            }
        }
        count += (size_t)to_boundary;
    }
    *length = count;
    return count > 0;
}

/// Appends UTF-16 units as quoted text: printable ASCII as it is, anything else as \uXXXX.
///
/// @param output  Where to append.
/// @param text    The units.
/// @param length  How many units.
/// @param cut     True if the text was longer than what was read, so "..." is added.
static void append_quoted(Output* output, const uint16_t* text, const size_t length, const bool cut) {
    append(output, "\"");
    for (size_t i = 0; i < length; i++) {
        if (text[i] >= 0x20 && text[i] < 0x7f && text[i] != '"' && text[i] != '\\') {
            append(output, "%c", (char)text[i]);
        }
        else {
            append(output, "\\u%04x", (unsigned)text[i]);
        }
    }
    append(output, cut ? "...\"" : "\"");
}

/// Appends a string argument. The slot may point to a std::wstring or straight to UTF-16 text; the first is
/// recognised by its capacity field (always 7 plus a multiple of 8), and anything unreadable is shown as hex.
///
/// @param output   Where to append.
/// @param read     Reads memory.
/// @param context  Passed to `read`.
/// @param value    The slot's value, a pointer.
static void append_string(Output* output, const WSModEventFormatReader read, void* context, const uint64_t value) {
    uint16_t text[MAX_STRING_CHARS + 1];
    uint64_t address = value;
    size_t length = 0;
    size_t limit = MAX_STRING_CHARS;
    uint8_t object[WSTRING_BYTES];

    if (value && read(value, object, sizeof object, context)) {
        uint64_t size;
        uint64_t capacity;
        uint64_t data;
        memcpy(&data, object, sizeof data);
        memcpy(&size, object + WSTRING_SIZE_OFFSET, sizeof size);
        memcpy(&capacity, object + WSTRING_CAPACITY_OFFSET, sizeof capacity);
        if (capacity >= WSTRING_INLINE_CAPACITY && (capacity & 7) == 7 && capacity < (1u << 24) && size <= capacity) {
            if (capacity == WSTRING_INLINE_CAPACITY) {
                // short strings live inside the object itself
                address = value;
            }
            else {
                address = data;
            }
            if (size < limit) {
                limit = (size_t)size;
            }
            if (size == 0) {
                append(output, "\"\"");
                return;
            }
        }
    }
    if (value && read_wide(read, context, address, text, limit, &length)) {
        append_quoted(output, text, length, length == MAX_STRING_CHARS);
    }
    else {
        append(output, "0x%llx", (unsigned long long)value);
    }
}

/// Walks the format string, formatting one slot per letter by the rules in the header.
size_t wsmod_event_format_args(const char* format, const uint64_t* slots, const size_t slot_count,
                               const WSModEventFormatReader read, void* context, char* out, const size_t out_size) {
    Output output = {.out = out, .size = out_size, .length = 0};
    if (out_size == 0) {
        return 0;
    }
    out[0] = '\0';
    for (size_t i = 0; format[i] && i < slot_count && i < WSMOD_EVENT_FORMAT_MAX_ARGS; i++) {
        const uint64_t value = slots[i];
        append(&output, "%s%c=", i ? " " : "", format[i]);
        switch (format[i]) {
        case 'i':
            append(&output, "%d", (int)(int32_t)(uint32_t)value);
            break;
        case 'b':
            append(&output, "%s", (value & 0xff) ? "true" : "false");
            break;
        case 'f': {
            // the game passes floats through a variable argument list, where they are doubles
            double number;
            memcpy(&number, &value, sizeof number);
            append(&output, "%g", number);
            break;
        }
        case 'S':
            append_string(&output, read, context, value);
            break;
        default:
            append(&output, "0x%llx", (unsigned long long)value);
            break;
        }
    }
    return output.length;
}
