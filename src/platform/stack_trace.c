// stack_trace.c - logging thread call stacks
//
// Unwinds a thread's stack with the x64 unwind tables and logs one line per frame as module+offset.
// It can do the calling thread, or suspend each other thread in turn and do them all. A caller who wants more
// about one thread can be called back with each frame's registers. When to do any of it is up to the caller.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "stack_trace.h"

#include "files.h"
#include "log.h"
#include "memory.h"

#include <windows.h>
#include <tlhelp32.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MAX_FRAMES 40

/// Writes "module+0xoffset" (or the bare address, if it is in no module) into `out`.
void wsmod_stack_describe_address(const uint64_t address, char* out, const size_t out_size) {
    HMODULE module = nullptr;
    char path[WSMOD_MAX_PATH];

    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)(uintptr_t)address, &module) &&
        GetModuleFileNameA(module, path, sizeof path)) {
        const char* name = strrchr(path, '\\');
        snprintf(out, out_size, "%s+0x%llx", name ? name + 1 : path,
                 (unsigned long long)(address - (uint64_t)(uintptr_t)module));
    }
    else {
        snprintf(out, out_size, "0x%llx", (unsigned long long)address);
    }
}

/// Describes the faulting instruction's address, then adds what ExceptionInformation says: [0] is non-zero for a write,
/// [1] the address touched.
void wsmod_stack_describe_access_violation(const void* record, char* out, const size_t out_size) {
    const EXCEPTION_RECORD* r = record;
    char where[WSMOD_MAX_PATH + 32];
    wsmod_stack_describe_address((uint64_t)(uintptr_t)r->ExceptionAddress, where, sizeof where);
    snprintf(out, out_size, "%s (%s 0x%llx)", where,
             r->NumberParameters > 0 && r->ExceptionInformation[0] ? "writing" : "reading",
             r->NumberParameters > 1 ? (unsigned long long)r->ExceptionInformation[1] : 0ull);
}

/// Finds the module the address would belong to, then checks it against the module's SizeOfImage.
bool wsmod_stack_in_module(const uint64_t address) {
    HMODULE module = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCSTR)(uintptr_t)address, &module)) {
        return false;
    }
    const uint8_t* base = (const uint8_t*)module;
    const IMAGE_NT_HEADERS* nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    return address >= (uint64_t)(uintptr_t)base && address - (uint64_t)(uintptr_t)base < nt->OptionalHeader.SizeOfImage;
}

/// One thread's stack, unwound: each frame's address and the callee-saved registers it ran with.
typedef struct {
    int count;
    uint64_t rip[MAX_FRAMES];
    WSModFrameRegisters registers[MAX_FRAMES];
} Stack;

/// Unwinds a stack into `out`. It takes no lock and writes nothing to the log, so it is safe while the thread is
/// suspended: that thread may be holding the log's lock or the loader's.
///
/// @param context  The thread's saved registers. The walk unwinds them in place, so they are no longer valid
///                 afterwards.
/// @param out      Receives the frames.
static void unwind(CONTEXT* context, Stack* out) {
    out->count = 0;
    while (out->count < MAX_FRAMES && context->Rip) {
        const WSModFrameRegisters registers = {
                context->Rbx, context->Rsi, context->Rdi, context->Rbp,
                context->R12, context->R13, context->R14, context->R15
            };
        out->rip[out->count] = context->Rip;
        out->registers[out->count] = registers;
        out->count++;

        DWORD64 image_base = 0;
        RUNTIME_FUNCTION* entry = RtlLookupFunctionEntry(context->Rip, &image_base, nullptr);
        if (entry) {
            void* handler_data = nullptr;
            DWORD64 establisher = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image_base, context->Rip, entry, context, &handler_data,
                             &establisher, nullptr);
        }
        else {
            // a leaf function with no unwind data: the return address is at the top of the stack (read safely: after
            // a bad unwind step the stack pointer may point anywhere)
            uint64_t return_address = 0;
            if (!wsmod_memory_read(context->Rsp, &return_address, sizeof return_address)) {
                break;
            }
            context->Rip = return_address;
            context->Rsp += 8;
        }
    }
}

/// Logs an unwound stack, one line a frame.
///
/// @param thread_id  The thread it is.
/// @param stack      Its frames.
/// @param detailed   True for the thread of interest: its header is labelled "(main thread)" and each frame is
///                   also passed to `visitor`.
/// @param visitor    Called for each frame when `detailed` is set; may be nullptr for none.
static void log_stack(const DWORD thread_id, const Stack* stack, const bool detailed,
                      const WSModFrameVisitor visitor) {
    wsmod_log("stack: thread %lu%s", (unsigned long)thread_id, detailed ? " (main thread)" : "");
    for (int frame = 0; frame < stack->count; frame++) {
        char where[WSMOD_MAX_PATH + 32];
        wsmod_stack_describe_address(stack->rip[frame], where, sizeof where);
        wsmod_log("stack:   #%d %s", frame, where);
        if (detailed && visitor) {
            visitor(frame, &stack->registers[frame]);
        }
    }
}

/// Suspends, reads and resumes every thread except the caller, logging each one's stack.
void wsmod_stack_log_all_threads(const uint32_t detail_thread_id, const WSModFrameVisitor visitor) {
    const DWORD self = GetCurrentThreadId();
    const DWORD pid = GetCurrentProcessId();
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        wsmod_log("stack: cannot list threads (error %lu)", GetLastError());
        return;
    }

    wsmod_log("stack: ---- all threads ----");
    static Stack stack; // about 4 KB: kept off the stack of a thread that may be short of it
    THREADENTRY32 entry = {.dwSize = sizeof entry};
    for (BOOL more = Thread32First(snapshot, &entry); more; more = Thread32Next(snapshot, &entry)) {
        if (entry.th32OwnerProcessID != pid || entry.th32ThreadID == self) {
            continue;
        }
        const HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, entry.th32ThreadID);
        if (!thread) {
            continue;
        }
        if (SuspendThread(thread) != (DWORD)-1) {
            // only unwind while it is suspended: describing and logging the frames can wait on a lock it holds
            CONTEXT context = {.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER};
            const bool read = GetThreadContext(thread, &context);
            if (read) {
                unwind(&context, &stack);
            }
            ResumeThread(thread);
            if (read) {
                log_stack(entry.th32ThreadID, &stack, entry.th32ThreadID == detail_thread_id, visitor);
            }
        }
        CloseHandle(thread);
    }
    CloseHandle(snapshot);
    wsmod_log("stack: ---- end of threads ----");
}

/// Unwinds a copy of the given registers and logs the stack.
void wsmod_stack_log_context(const char* reason, const void* context) {
    CONTEXT copy;
    memcpy(&copy, context, sizeof copy);
    wsmod_log("stack: %s", reason);
    Stack stack;
    unwind(&copy, &stack);
    log_stack(GetCurrentThreadId(), &stack, false, nullptr);
}

/// Captures the calling thread's own context and logs its stack.
void wsmod_stack_log_current_thread(const char* reason) {
    CONTEXT context;
    RtlCaptureContext(&context);
    wsmod_log("stack: %s", reason);
    Stack stack;
    unwind(&context, &stack);
    log_stack(GetCurrentThreadId(), &stack, false, nullptr);
}
