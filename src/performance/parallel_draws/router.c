// router.c - the thunks that send renderer calls to the calling thread's copy (see router.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "router.h"

#include "../../platform/log.h"

#include <windows.h>

#include <stdint.h>
#include <string.h>

/// Where the TEB keeps the first 64 TLS slots (TlsSlots), read through gs on x64.
static constexpr uint32_t TEB_TLS_SLOTS = 0x1480;
/// How many TLS slots the TEB holds itself; a TLS index from TlsAlloc below this is read at TEB_TLS_SLOTS.
static constexpr DWORD TEB_TLS_SLOT_COUNT = 64;
/// Each thunk's size: 29 bytes of code, padded with int3.
static constexpr size_t THUNK_SIZE = 32;

/// One thunk's code, with its three operands written in by build_thunk:
///   mov rax, gs:[TEB_TLS_SLOTS + 8 * index]   65 48 8b 04 25 <disp32>
///   test rax, rax                              48 85 c0
///   jnz copy                                   75 06
///   jmp [rip + original's slot]                ff 25 <rel32>
/// copy:
///   mov rcx, rax                               48 89 c1
///   jmp [rip + the copies' slot]               ff 25 <rel32>
static constexpr uint8_t THUNK_CODE[] = {
        0x65, 0x48, 0x8b, 0x04, 0x25, 0, 0, 0, 0,
        0x48, 0x85, 0xc0,
        0x75, 0x06,
        0xff, 0x25, 0, 0, 0, 0,
        0x48, 0x89, 0xc1,
        0xff, 0x25, 0, 0, 0, 0,
    };
static_assert(sizeof THUNK_CODE <= THUNK_SIZE, "a thunk must fit its slot");

/// The code of a thunk for a slot that always goes to the object, with its two operands written in by
/// build_object_thunk:
///   mov rcx, <the object>                      48 b9 <imm64>
///   jmp [rip + original's slot]                ff 25 <rel32>
static constexpr uint8_t OBJECT_THUNK_CODE[] = {
        0x48, 0xb9, 0, 0, 0, 0, 0, 0, 0, 0,
        0xff, 0x25, 0, 0, 0, 0,
    };
static_assert(sizeof OBJECT_THUNK_CODE <= THUNK_SIZE, "a thunk must fit its slot");
static constexpr size_t OBJECT_THUNK_OBJECT_AT = 2; // the imm64
static constexpr size_t OBJECT_THUNK_ORIGINAL_AT = 12; // rel32 of the jmp, which ends at 16
static constexpr size_t THUNK_TLS_AT = 5; // the gs displacement
static constexpr size_t THUNK_ORIGINAL_AT = 16; // rel32 of the first jmp, which ends at 20
static constexpr size_t THUNK_COPY_AT = 25; // rel32 of the second jmp, which ends at 29

struct WSModRouter {
    DWORD tls; ///< The TLS index whose slot holds the calling thread's copy.
    size_t slots; ///< How many methods the vtable has.
    void* const* original; ///< The object's own vtable, to check it before swapping.
    uint8_t* thunks; ///< `slots` thunks; their addresses are the vtable that is swapped in.
    void** thunk_table; ///< The table of thunk addresses: the object's new vtable.
    void** original_table; ///< A copy of the original vtable, which the thunks jump through.
    void** copy_table; ///< The copies' vtable, which the thunks also jump through.
};

/// Writes the rel32 at `at` in `thunk` so that the instruction ending at `end` reaches `target`.
///
/// @param thunk   The thunk's code.
/// @param at      Where the rel32 is in it.
/// @param end     Where the instruction that holds it ends.
/// @param target  The address the instruction must reach (a table entry the jmp reads).
static void write_rel32(uint8_t* thunk, const size_t at, const size_t end, const void* target) {
    const int64_t rel = (const uint8_t*)target - (thunk + end);
    const int32_t rel32 = (int32_t)rel;
    memcpy(thunk + at, &rel32, sizeof rel32);
}

/// Writes one slot's thunk: THUNK_CODE, padded with int3, with the TLS slot's displacement and both jumps written in.
///
/// @param thunk          The thunk's THUNK_SIZE bytes.
/// @param tls            The TLS index whose slot holds the calling thread's copy.
/// @param original_slot  The slot's entry in the copy of the original vtable, which the first jmp reads.
/// @param copy_slot      The slot's entry in the copies' vtable, which the second jmp reads.
static void build_thunk(uint8_t* thunk, const DWORD tls, void* const* original_slot, void* const* copy_slot) {
    memset(thunk, 0xcc, THUNK_SIZE);
    memcpy(thunk, THUNK_CODE, sizeof THUNK_CODE);
    const uint32_t displacement = TEB_TLS_SLOTS + 8 * tls;
    memcpy(thunk + THUNK_TLS_AT, &displacement, sizeof displacement);
    write_rel32(thunk, THUNK_ORIGINAL_AT, THUNK_ORIGINAL_AT + 4, original_slot);
    write_rel32(thunk, THUNK_COPY_AT, THUNK_COPY_AT + 4, copy_slot);
}

/// Writes the thunk of a slot that always goes to the object: OBJECT_THUNK_CODE, padded with int3, with the object
/// and the jump written in.
///
/// @param thunk          The thunk's THUNK_SIZE bytes.
/// @param object         The object, loaded into rcx as `this`.
/// @param original_slot  The slot's entry in the copy of the original vtable, which the jmp reads.
static void build_object_thunk(uint8_t* thunk, const void* object, void* const* original_slot) {
    memset(thunk, 0xcc, THUNK_SIZE);
    memcpy(thunk, OBJECT_THUNK_CODE, sizeof OBJECT_THUNK_CODE);
    const uint64_t address = (uint64_t)(uintptr_t)object;
    memcpy(thunk + OBJECT_THUNK_OBJECT_AT, &address, sizeof address);
    write_rel32(thunk, OBJECT_THUNK_ORIGINAL_AT, OBJECT_THUNK_ORIGINAL_AT + 4, original_slot);
}

/// Allocates one block for the thunks and the three tables (so every rel32 reaches), fills it, then makes it
/// read-only and executable.
WSModRouter* wsmod_router_create(void* object, void* const* original, const size_t slots, void* const* replacements,
                                 const bool* to_object) {
    const DWORD tls = TlsAlloc();
    if (tls == TLS_OUT_OF_INDEXES || tls >= TEB_TLS_SLOT_COUNT) {
        wsmod_log("parallel_draws: no TLS slot the thunks can read (got %lu)", tls);
        if (tls != TLS_OUT_OF_INDEXES) {
            TlsFree(tls);
        }
        return nullptr;
    }
    const size_t code_size = slots * THUNK_SIZE;
    // each table is preceded by the original's entry before slot 0 (its type information), as a C++ vtable is
    const size_t table_size = (slots + 1) * sizeof(void*);
    const size_t size = sizeof(WSModRouter) + code_size + 3 * table_size;
    uint8_t* block = VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!block) {
        wsmod_log("parallel_draws: could not allocate the renderer's thunks (error %lu)", GetLastError());
        TlsFree(tls);
        return nullptr;
    }
    WSModRouter* router = (WSModRouter*)block;
    router->tls = tls;
    router->slots = slots;
    router->original = original;
    router->thunks = block + sizeof(WSModRouter);
    void** tables = (void**)(router->thunks + code_size);
    router->thunk_table = tables + 1;
    router->original_table = tables + (slots + 1) + 1;
    router->copy_table = tables + 2 * (slots + 1) + 1;
    router->thunk_table[-1] = original[-1];
    router->original_table[-1] = original[-1];
    router->copy_table[-1] = original[-1];
    for (size_t i = 0; i < slots; i++) {
        uint8_t* thunk = router->thunks + i * THUNK_SIZE;
        router->original_table[i] = original[i];
        router->thunk_table[i] = thunk;
        if (to_object[i]) {
            // the object's own calls and a copy's both reach the object's original method
            build_object_thunk(thunk, object, &router->original_table[i]);
            router->copy_table[i] = thunk;
            continue;
        }
        router->copy_table[i] = replacements[i] ? replacements[i] : original[i];
        build_thunk(thunk, tls, &router->original_table[i], &router->copy_table[i]);
    }
    DWORD old;
    if (!VirtualProtect(block, size, PAGE_EXECUTE_READ, &old)) {
        wsmod_log("parallel_draws: could not make the renderer's thunks executable (error %lu)", GetLastError());
        VirtualFree(block, 0, MEM_RELEASE);
        TlsFree(tls);
        return nullptr;
    }
    FlushInstructionCache(GetCurrentProcess(), block, size);
    return router;
}

/// Returns copy_table, built by wsmod_router_create.
void* const* wsmod_router_copy_vtable(const WSModRouter* router) {
    return router->copy_table;
}

/// Swaps the object's vtable pointer from `expected` to `wanted` with one aligned 8-byte compare-and-exchange, so
/// another thread calling a method meanwhile reads either vtable whole.
///
/// @param object    The object, whose first 8 bytes are its vtable pointer.
/// @param expected  The vtable it must have.
/// @param wanted    The vtable it gets.
/// @return False if the object's vtable was not `expected`.
static bool swap_vtable(void* object, void* const* expected, void* const* wanted) {
    void* volatile* vtable = (void* volatile*)object;
    return InterlockedCompareExchangePointer(vtable, (void*)wanted, (void*)expected) == (void*)expected;
}

/// Swaps the original vtable for the thunks' table.
bool wsmod_router_install(const WSModRouter* router, void* object) {
    return swap_vtable(object, router->original, (void* const*)router->thunk_table);
}

/// Swaps the thunks' table for the original vtable.
bool wsmod_router_uninstall(const WSModRouter* router, void* object) {
    return swap_vtable(object, (void* const*)router->thunk_table, router->original);
}

/// Sets the calling thread's value of the TLS slot that the thunks read.
void wsmod_router_set_thread_copy(const WSModRouter* router, void* copy) {
    TlsSetValue(router->tls, copy);
}
