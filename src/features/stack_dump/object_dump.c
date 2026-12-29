// object_dump.c - what the main thread's registers point to
//
// For a frame of a stuck thread, shows the objects its saved registers point to: each word, annotated as code,
// as an object (named by the vtable address in its first word), or as a thread handle resolved to a thread id.
// That is how a stuck wait can be traced to the object it waits on. A debugging heuristic for finding hangs,
// not a general tool, so it lives with the stack_dump feature and not in the platform.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "object_dump.h"

#include "../../platform/files.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"

#include <windows.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define OBJECT_BYTES 0x200 // how much of each object a register points to is shown
#define OBJECT_QWORDS (OBJECT_BYTES / 8)
#define MEMBER_BYTES 0x40  // how much of each object found inside an object is shown
#define MEMBER_QWORDS (MEMBER_BYTES / 8)
#define MAX_OBJECTS 128

/// Describes what an 8-byte value inside an object looks like: a code address, a pointer to an object whose
/// first word is a code address (its vtable, which names the class), a thread handle, or nothing special.
///
/// @param value     The 8-byte value to describe.
/// @param out       Receives the description, or an empty string if the value is nothing special.
/// @param out_size  Size of `out`, in bytes.
static void annotate_value(const uint64_t value, char* out, const size_t out_size) {
    char where[WSMOD_MAX_PATH + 32];
    uint64_t first = 0;

    out[0] = '\0';
    if (wsmod_stack_in_module(value)) {
        wsmod_stack_describe_address(value, where, sizeof where);
        snprintf(out, out_size, "code %s", where);
    }
    else if (wsmod_memory_read(value, &first, sizeof first)) {
        if (wsmod_stack_in_module(first)) {
            wsmod_stack_describe_address(first, where, sizeof where);
            snprintf(out, out_size, "object, vtable %s", where);
        }
        else {
            snprintf(out, out_size, "pointer, first word 0x%llx", (unsigned long long)first);
        }
    }
    else if (value < 0x100000 && (value & 3) == 0) {
        const DWORD thread_id = GetThreadId((HANDLE)(uintptr_t)value);
        if (thread_id) {
            snprintf(out, out_size, "THREAD HANDLE -> thread %lu", (unsigned long)thread_id);
        }
    }
}

/// Logs the first `qwords` words of the object at `address`, each annotated, skipping zeros.
///
/// @param indent        Text put before each log line.
/// @param address       Where the object starts.
/// @param qwords        How many 8-byte words to log (at most OBJECT_QWORDS).
/// @param members       Receives the address of each word that points to an object with a vtable, or nullptr
///                      to not collect them. Holds at most MAX_OBJECTS entries.
/// @param member_count  In and out: how many entries `members` holds. Unused when `members` is nullptr.
static void log_object_words(const char* indent, const uint64_t address, const size_t qwords,
                             uint64_t* members, int* member_count) {
    uint64_t words[OBJECT_QWORDS];
    if (!wsmod_memory_read(address, words, qwords * sizeof words[0])) {
        return;
    }
    for (size_t i = 0; i < qwords; i++) {
        if (!words[i] || (i && words[i] == words[i - 1])) {
            continue; // zeros and runs of the same value (arrays of identical slots) add only noise
        }
        char note[WSMOD_MAX_PATH + 64];
        annotate_value(words[i], note, sizeof note);
        wsmod_log("stack_dump: %s+0x%zx = 0x%llx %s", indent, i * 8, (unsigned long long)words[i], note);
        if (members && strstr(note, "object, vtable") && *member_count < MAX_OBJECTS) {
            members[*member_count] = words[i];
            (*member_count)++;
        }
    }
}

/// Shows each saved register of one frame that points to an object, and the objects inside it. Objects already
/// shown for this thread are skipped. Called once per frame, innermost first, so frame 0 starts a new thread.
void wsmod_object_dump_frame(const int frame, const WSModFrameRegisters* registers) {
    static uint64_t seen[MAX_OBJECTS];
    static int seen_count;
    const uint64_t values[] = {
            registers->rbx, registers->rsi, registers->rdi, registers->rbp,
            registers->r12, registers->r13, registers->r14, registers->r15
        };
    const char* names[] = {"rbx", "rsi", "rdi", "rbp", "r12", "r13", "r14", "r15"};

    if (frame == 0) {
        seen_count = 0;
    }
    for (size_t value_index = 0; value_index < sizeof values / sizeof values[0]; value_index++) {
        bool known = false;
        for (int i = 0; i < seen_count; i++) {
            known = known || seen[i] == values[value_index];
        }
        uint64_t probe;
        if (known || !wsmod_memory_read(values[value_index], &probe, sizeof probe) || seen_count >= MAX_OBJECTS) {
            continue;
        }
        seen[seen_count] = values[value_index];
        seen_count++;

        uint64_t members[MAX_OBJECTS];
        int member_count = 0;
        wsmod_log("stack_dump:   frame %d %s = object at 0x%llx", frame, names[value_index],
                  (unsigned long long)values[value_index]);
        log_object_words("    obj", values[value_index], OBJECT_QWORDS, members, &member_count);
        for (int member = 0; member < member_count; member++) {
            wsmod_log("stack_dump:     member object at 0x%llx", (unsigned long long)members[member]);
            log_object_words("      mem", members[member], MEMBER_QWORDS, nullptr, nullptr);
        }
    }
}
