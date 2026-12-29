// test_event_format.c - host unit tests of `event_tracer`'s `event_format`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "features/event_tracer/event_format.h"
#include <stdint.h>
#include <string.h>

// A fake game memory for test_event_format: a few blocks at made-up addresses, and a reader that only finds those.
typedef struct {
    uint64_t address;
    const void* bytes;
    size_t size;
} FakeBlock;

typedef struct {
    const FakeBlock* blocks;
    size_t count;
} FakeMemory;

/// Copies from the fake block, like a mapped page would: the rest of the block's last page reads as zeros, and
/// anything beyond that fails like an unmapped address.
///
/// @param address  Where to read, in the fake memory.
/// @param out      Receives the bytes.
/// @param size     How many bytes.
/// @param context  The FakeMemory.
/// @return False if the range is not within one block's pages.
static bool fake_read(const uint64_t address, void* out, const size_t size, void* context) {
    const FakeMemory* memory = context;
    for (size_t i = 0; i < memory->count; i++) {
        const FakeBlock* block = &memory->blocks[i];
        const uint64_t page_end = (block->address + block->size + 4095) & ~(uint64_t)4095;
        if (address >= block->address && address + size <= page_end) {
            memset(out, 0, size);
            for (size_t byte = 0; byte < size; byte++) {
                if (address + byte < block->address + block->size) {
                    ((uint8_t*)out)[byte] = ((const uint8_t*)block->bytes)[address + byte - block->address];
                }
            }
            return true;
        }
    }
    return false;
}

/// Formats one event's arguments with the fake memory.
///
/// @param format  The argument letters.
/// @param slots   The argument slots.
/// @param count   How many slots.
/// @param memory  The fake memory strings are read from.
/// @return The text, in a static buffer that the next call overwrites.
static const char* format_event(const char* format, const uint64_t* slots, const size_t count,
                                const FakeMemory* memory) {
    static char text[256];
    (void)wsmod_event_format_args(format, slots, count, fake_read, (void*)memory, text, sizeof text);
    return text;
}

/// Each argument letter, both string layouts, unreadable pointers, and the size limits.
static void test_event_format() {
    // a std::wstring with its text inline (capacity 7), another on the heap (capacity 15), and bare UTF-16
    constexpr uint16_t inline_text[8] = {'H', 'i', 0};
    uint8_t inline_string[32] = {};
    memcpy(inline_string, inline_text, sizeof inline_text);
    constexpr uint64_t inline_size = 2;
    constexpr uint64_t inline_capacity = 7;
    memcpy(inline_string + 16, &inline_size, 8);
    memcpy(inline_string + 24, &inline_capacity, 8);

    constexpr uint16_t heap_text[16] = {'M', 'a', 'i', 'l', ' ', 'n', 'o', '.', '9', 0};
    constexpr uint64_t heap_pointer = 0x5000;
    constexpr uint64_t heap_size = 9;
    constexpr uint64_t heap_capacity = 15;
    uint8_t heap_string[32] = {};
    memcpy(heap_string, &heap_pointer, 8);
    memcpy(heap_string + 16, &heap_size, 8);
    memcpy(heap_string + 24, &heap_capacity, 8);

    constexpr uint16_t bare[6] = {'a', '"', 0x263a, 'z', 0};
    const FakeBlock blocks[] = {
            {.address = 0x1000, .bytes = inline_string, .size = sizeof inline_string},
            {.address = 0x2000, .bytes = heap_string, .size = sizeof heap_string},
            {.address = 0x5000, .bytes = heap_text, .size = sizeof heap_text},
            {.address = 0x3000, .bytes = bare, .size = sizeof bare},
        };
    const FakeMemory memory = {.blocks = blocks, .count = sizeof blocks / sizeof blocks[0]};

    constexpr uint64_t numbers[] = {0xfffffffb, 0x100000001, 0x7b};
    CHECK(strcmp(format_event("ibU", numbers, 3, &memory), "i=-5 b=true U=0x7b") == 0);
    constexpr uint64_t zero_bool[] = {0x100};
    CHECK(strcmp(format_event("b", zero_bool, 1, &memory), "b=false") == 0); // only the low byte counts

    constexpr double half = 0.5;
    uint64_t as_bits;
    memcpy(&as_bits, &half, sizeof as_bits);
    CHECK(strcmp(format_event("f", &as_bits, 1, &memory), "f=0.5") == 0);

    constexpr uint64_t strings[] = {0x1000, 0x2000, 0x3000};
    CHECK(strcmp(format_event("SSS", strings, 3, &memory), "S=\"Hi\" S=\"Mail no.9\" S=\"a\\u0022\\u263az\"") == 0);
    constexpr uint64_t bad[] = {0xdead0000, 0};
    CHECK(strcmp(format_event("SS", bad, 2, &memory), "S=0xdead0000 S=0x0") == 0); // unreadable and null: raw value

    // letters without a slot are left out, and so are slots without a letter
    CHECK(strcmp(format_event("iii", numbers, 2, &memory), "i=-5 i=1") == 0);
    CHECK(strcmp(format_event("i", numbers, 3, &memory), "i=-5") == 0);
    CHECK(strcmp(format_event("", numbers, 3, &memory), "") == 0);

    // a buffer too small cuts the text but stays terminated, and a zero-size buffer is left alone
    char small[8];
    const size_t written = wsmod_event_format_args("iii", numbers, 3, fake_read, (void*)&memory, small, sizeof small);
    CHECK(written == strlen(small) && written < sizeof small && strncmp(small, "i=-5 i=", 6) == 0);
    CHECK(wsmod_event_format_args("i", numbers, 1, fake_read, (void*)&memory, small, 0) == 0);

    // a long string is cut with "..."
    uint16_t long_text[80];
    for (int i = 0; i < 79; i++) {
        long_text[i] = 'x';
    }
    long_text[79] = 0;
    const FakeBlock long_block[] = {{.address = 0x4000, .bytes = long_text, .size = sizeof long_text}};
    const FakeMemory long_memory = {.blocks = long_block, .count = 1};
    constexpr uint64_t long_pointer[] = {0x4000};
    const char* cut = format_event("S", long_pointer, 1, &long_memory);
    CHECK(strlen(cut) == strlen("S=\"") + 64 + strlen("...\"") && strcmp(cut + strlen(cut) - 4, "...\"") == 0);
}

/// Runs test_event_format.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_event_format();
    return check_report();
}
