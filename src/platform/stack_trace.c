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


/// Logs the stack of one suspended thread.
///
/// @param thread_id  The thread being logged.
/// @param context    The thread's saved registers. The walk unwinds them in place, so they are no longer
///                   valid afterwards.
/// @param detailed   True for the thread of interest: its header is labelled "(main thread)" and each frame is
///                   also passed to `visitor`.
/// @param visitor    Called for each frame when `detailed` is set; may be nullptr for none.
static void log_thread_stack(const DWORD thread_id, CONTEXT* context, const bool detailed,
                             const WSModFrameVisitor visitor) {
    wsmod_log("stack: thread %lu%s", (unsigned long)thread_id, detailed ? " (main thread)" : "");

    for (int frame = 0; frame < MAX_FRAMES && context->Rip; frame++) {
        char where[WSMOD_MAX_PATH + 32];
        wsmod_stack_describe_address(context->Rip, where, sizeof where);
        wsmod_log("stack:   #%d %s", frame, where);
        if (detailed && visitor) {
            const WSModFrameRegisters registers = {
                    context->Rbx, context->Rsi, context->Rdi, context->Rbp,
                    context->R12, context->R13, context->R14, context->R15
                };
            visitor(frame, &registers);
        }

        DWORD64 image_base = 0;
        RUNTIME_FUNCTION* entry = RtlLookupFunctionEntry(context->Rip, &image_base, nullptr);
        if (entry) {
            void* handler_data = nullptr;
            DWORD64 establisher = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image_base, context->Rip, entry, context, &handler_data,
                             &establisher, nullptr);
        }
        else {
            // a leaf function with no unwind data: the return address is at the top of the stack
            context->Rip = *(DWORD64*)context->Rsp;
            context->Rsp += 8;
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
            CONTEXT context = {.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER};
            if (GetThreadContext(thread, &context)) {
                log_thread_stack(entry.th32ThreadID, &context, entry.th32ThreadID == detail_thread_id, visitor);
            }
            ResumeThread(thread);
        }
        CloseHandle(thread);
    }
    CloseHandle(snapshot);
    wsmod_log("stack: ---- end of threads ----");
}

/// Captures the calling thread's own context and logs its stack.
void wsmod_stack_log_current_thread(const char* reason) {
    CONTEXT context;
    RtlCaptureContext(&context);
    wsmod_log("stack: %s", reason);
    log_thread_stack(GetCurrentThreadId(), &context, false, nullptr);
}
