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

#include <stdatomic.h>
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

/// Call to turn an access violation into text for a log line: where it happened, whether it was reading or writing,
/// and the address it touched, as "module.dll+0xoffset (reading 0x1234)".
///
/// @param record    The exception's record, an EXCEPTION_RECORD with the code EXCEPTION_ACCESS_VIOLATION (not
///                  changed).
/// @param out       Receives the text.
/// @param out_size  Size of `out`, in bytes.
static void describe_access_violation(const void* record, char* out, const size_t out_size) {
    const EXCEPTION_RECORD* exception = record;
    char where[WSMOD_MAX_PATH + 32];
    wsmod_stack_describe_address((uint64_t)(uintptr_t)exception->ExceptionAddress, where, sizeof where);
    snprintf(out, out_size, "%s (%s 0x%llx)", where,
             exception->NumberParameters > 0 && exception->ExceptionInformation[0] ? "writing" : "reading",
             exception->NumberParameters > 1 ? (unsigned long long)exception->ExceptionInformation[1] : 0ull);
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
///                 afterward.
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
/// @param detailed   True for the thread of interest: its header is labeled "(main thread)" and each frame is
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

/// Suspends, reads, and resumes every thread except the caller, logging each one's stack.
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

/// Call to log the call stack that starts at saved registers, e.g. an exception's: it logs `reason`, then the
/// stack, innermost first. Call it on the thread the registers are from.
///
/// @param reason   A short label written before the stack.
/// @param context  The registers, a CONTEXT (not changed).
static void log_context(const char* reason, const void* context) {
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
    log_context(reason, &context);
}

// ---------------------------------------------------------------------------------------------------------------
// watching for access violations

/// The most features that watch for access violations.
static constexpr size_t MAX_CRASH_WATCHERS = 8;

/// One watcher: its name, its filter, and whether its first access violation has been logged.
typedef struct {
    const char* owner;
    WSModCrashFilter* filter;
    atomic_bool logged;
} CrashWatcher;

static CrashWatcher g_crash_watchers[MAX_CRASH_WATCHERS];
/// How many of g_crash_watchers are set up (each fully before this counts it).
static atomic_size_t g_crash_watcher_count;
static PVOID g_crash_handler; ///< The vectored handler, added with the first watcher (apply runs on one thread).

/// A vectored exception handler: offers an access violation to each watcher's filter, and logs it for the first that
/// claims it and has logged none yet. (`exception` is not const: the handler must match PVECTORED_EXCEPTION_HANDLER.)
///
/// @param exception  The exception's record and the thread's registers.
/// @return EXCEPTION_CONTINUE_SEARCH always: the exception is handled as without this.
static LONG WINAPI watch_access_violation(EXCEPTION_POINTERS* exception) {
    const EXCEPTION_RECORD* record = exception->ExceptionRecord;
    if (record->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const size_t count = atomic_load_explicit(&g_crash_watcher_count, memory_order_acquire);
    for (size_t i = 0; i < count; i++) {
        CrashWatcher* watcher = &g_crash_watchers[i];
        char detail[160] = "";
        if (!watcher->filter(detail, sizeof detail) || atomic_exchange(&watcher->logged, true)) {
            continue;
        }
        char where[WSMOD_MAX_PATH + 64];
        describe_access_violation(record, where, sizeof where);
        const CONTEXT* registers = exception->ContextRecord;
        wsmod_log("%s: access violation at %s on thread %lu%s%s%s; rax %llx rbx %llx rcx %llx rdx %llx rsi %llx "
                  "rdi %llx r8 %llx r9 %llx", watcher->owner, where, GetCurrentThreadId(), detail[0] ? " (" : "",
                  detail, detail[0] ? ")" : "", registers->Rax, registers->Rbx, registers->Rcx, registers->Rdx,
                  registers->Rsi, registers->Rdi, registers->R8, registers->R9);
        char reason[96];
        snprintf(reason, sizeof reason, "%s: the stack at the access violation", watcher->owner);
        log_context(reason, registers);
        break; // one log for one exception
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

/// Adds the watcher to g_crash_watchers, and the vectored handler with the first one.
bool wsmod_stack_watch_access_violations(const char* owner, WSModCrashFilter* filter) {
    const size_t count = atomic_load_explicit(&g_crash_watcher_count, memory_order_relaxed);
    if (count == MAX_CRASH_WATCHERS) {
        return false;
    }
    if (!g_crash_handler) {
        g_crash_handler = AddVectoredExceptionHandler(1, watch_access_violation);
        if (!g_crash_handler) {
            return false;
        }
    }
    g_crash_watchers[count].owner = owner;
    g_crash_watchers[count].filter = filter;
    atomic_store_explicit(&g_crash_watchers[count].logged, false, memory_order_relaxed);
    atomic_store_explicit(&g_crash_watcher_count, count + 1, memory_order_release); // set up before it is counted
    return true;
}
