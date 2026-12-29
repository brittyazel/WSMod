// test_router.c - tests of `parallel_draws`' `router`: its thunks, called as the game calls its renderer
//
// A Windows program, run under Wine by run_wine_test.sh: the thunks are x64 code that reads the thread's TLS slots
// from the TEB. A stand-in object's methods report which method ran, on which object, with which arguments.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/parallel_draws/router.h"
#include "platform/log.h"

#include <windows.h>

#include <stdint.h>
#include <string.h>

/// A method with arguments in registers of both kinds and on the stack.
typedef double Method(void* self, int small, double real, void* pointer, int64_t wide, double last);

/// The stand-in for the renderer and its copies: only a vtable pointer.
typedef struct {
    void* const* vtable;
} Object;

/// What the last method called was given.
static void* g_self;
static bool g_arguments_right;

/// Notes the object and whether the arguments are the ones `call` passes.
///
/// @param self     The object the method ran on.
/// @param small    1.
/// @param real     2.5.
/// @param pointer  The address of g_self.
/// @param wide     A value wider than 32 bits.
/// @param last     5.25.
static void note(void* self, const int small, const double real, const void* pointer, const int64_t wide,
                 const double last) {
    g_self = self;
    g_arguments_right = small == 1 && real == 2.5 && pointer == &g_self && wide == 0x123456789abc && last == 5.25;
}

/// The object's own method.
///
/// @return 10.
static double original_method(void* self, const int small, const double real, void* pointer, const int64_t wide,
                              const double last) {
    note(self, small, real, pointer, wide, last);
    return 10;
}

/// The method copies get in slot 0.
///
/// @return 20.
static double replacement_method(void* self, const int small, const double real, void* pointer, const int64_t wide,
                                 const double last) {
    note(self, small, real, pointer, wide, last);
    return 20;
}

/// The router logs through this; the test needs no log.
void wsmod_log([[maybe_unused]] const char* format, ...) {}

/// Calls a method of the object through its vtable.
///
/// @param object  The object.
/// @param slot    The method's slot.
/// @return What the method returned.
static double call(Object* object, const size_t slot) {
    Method* method = (Method*)object->vtable[slot];
    return method(object, 1, 2.5, &g_self, 0x123456789abc, 5.25);
}

/// Whether a call reaches the method that returns `result`, on `self`, with its arguments.
///
/// @param object  The object called.
/// @param slot    The method's slot.
/// @param result  The return value expected.
/// @param self    The object the method must run on.
/// @return True if it does.
static bool reaches(Object* object, const size_t slot, const double result, const void* self) {
    g_self = nullptr;
    g_arguments_right = false;
    const double got = call(object, slot);
    return got == result && g_self == self && g_arguments_right;
}

static constexpr size_t SLOTS = 3; // 0: replaced for copies, 1: the original for copies too, 2: always the object's
static bool g_other_thread_right;

/// A thread that never sets a copy: its calls reach the object itself.
///
/// @param object  The object.
/// @return 0.
static DWORD WINAPI other_thread(void* object) {
    g_other_thread_right = reaches(object, 0, 10, object) && reaches(object, 1, 10, object);
    return 0;
}

/// Makes a router and calls through it: without a copy, with one, on another thread meanwhile, and after both are gone.
///
/// @param in_expansion  Whether its thunks must read the thread's expansion table (gs:[0x1780]) or the TEB's own slots.
static void check_router(const bool in_expansion) {
    // the entry before slot 0 is the type information's, which the router copies
    void* const table[1 + SLOTS] = {nullptr, (void*)original_method, (void*)original_method, (void*)original_method};
    void* const replacements[SLOTS] = {(void*)replacement_method, nullptr, nullptr};
    const bool to_object[SLOTS] = {false, false, true};
    Object object = {.vtable = table + 1};
    WSModRouter* router = wsmod_router_create(&object, table + 1, SLOTS, replacements, to_object);
    CHECK(router != nullptr);
    if (!router) {
        return;
    }
    Object copy = {.vtable = wsmod_router_copy_vtable(router)};
    CHECK(wsmod_router_install(router, &object));

    // the thunk starts with mov rax, gs:[disp32]
    uint32_t displacement;
    memcpy(&displacement, (const uint8_t*)object.vtable[0] + 5, sizeof displacement);
    CHECK((displacement == 0x1780) == in_expansion);
    CHECK(in_expansion || (displacement >= 0x1480 && displacement < 0x1680));

    for (size_t slot = 0; slot < SLOTS; slot++) {
        CHECK(reaches(&object, slot, 10, &object));
    }
    CHECK(wsmod_router_thread_copy(router) == nullptr);
    CHECK(wsmod_router_set_thread_copy(router, &copy));
    CHECK(wsmod_router_thread_copy(router) == &copy);
    CHECK(reaches(&object, 0, 20, &copy));
    CHECK(reaches(&object, 1, 10, &copy));
    CHECK(reaches(&object, 2, 10, &object));
    CHECK(reaches(&copy, 2, 10, &object));

    g_other_thread_right = false;
    const HANDLE thread = CreateThread(nullptr, 0, other_thread, &object, 0, nullptr);
    CHECK(thread != nullptr);
    if (thread) {
        CHECK(WaitForSingleObject(thread, 10000) == WAIT_OBJECT_0);
        CloseHandle(thread);
    }
    CHECK(g_other_thread_right);

    CHECK(wsmod_router_set_thread_copy(router, nullptr));
    CHECK(wsmod_router_thread_copy(router) == nullptr);
    CHECK(reaches(&object, 0, 10, &object));
    CHECK(wsmod_router_uninstall(router, &object));
    CHECK(object.vtable == table + 1);
}

/// A slot reserved before the TEB's own run out is one of them; after that, the expansion table's are used.
///
/// @return 0 if every check passed.
int main() {
    wsmod_router_reserve();
    DWORD taken = 0;
    while (taken < 64) {
        taken = TlsAlloc(); // never given back
        CHECK(taken != TLS_OUT_OF_INDEXES);
    }
    check_router(false);
    check_router(true);
    return check_report();
}
