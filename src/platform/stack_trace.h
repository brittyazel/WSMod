// stack_trace - where is each thread? Logging call stacks.
//
// A diagnostic tool: it writes call stacks to wsmod.log and changes nothing about the game. Deciding when
// to use it, and what more to show, is left to the caller.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_STACK_TRACE_H
#define WSMOD_STACK_TRACE_H

#include <stddef.h>
#include <stdint.h>

/// The callee-saved registers of one stack frame, as they were while that frame ran.
typedef struct WSModFrameRegisters {
    uint64_t rbx;
    uint64_t rsi;
    uint64_t rdi;
    uint64_t rbp;
    uint64_t r12;
    uint64_t r13;
    uint64_t r14;
    uint64_t r15;
} WSModFrameRegisters;

/// A function called for each frame of the thread given extra detail. Frames come innermost first, so frame 0
/// starts a new thread.
typedef void (*WSModFrameVisitor)(int frame, const WSModFrameRegisters* registers);

/// Call to turn an address into text for a log line: "module.dll+0xoffset", or the bare address if it is in no
/// loaded module.
///
/// @param address   The address to describe.
/// @param out       Receives the text.
/// @param out_size  Size of `out`, in bytes.
void wsmod_stack_describe_address(uint64_t address, char* out, size_t out_size);

/// Call to turn an access violation into text for a log line: where it happened, whether it was reading or writing,
/// and the address it touched, as "module.dll+0xoffset (reading 0x1234)".
///
/// @param record    The exception's record, an EXCEPTION_RECORD with the code EXCEPTION_ACCESS_VIOLATION (not
///                  changed).
/// @param out       Receives the text.
/// @param out_size  Size of `out`, in bytes.
void wsmod_stack_describe_access_violation(const void* record, char* out, size_t out_size);

/// Call to tell code (or a module's data) from the heap: whether an address lies inside a loaded module's image,
/// not merely near one.
///
/// @param address  The address to test.
/// @return True if it is inside a module's image.
[[nodiscard]] bool wsmod_stack_in_module(uint64_t address);

/// Call to record where the calling thread is right now: it logs `reason`, then this thread's call stack.
///
/// @param reason  A short label written before the stack.
void wsmod_stack_log_current_thread(const char* reason);

/// Call to log the call stack that starts at saved registers, e.g. an exception's: it logs `reason`, then the
/// stack, innermost first. Call it on the thread the registers are from.
///
/// @param reason   A short label written before the stack.
/// @param context  The registers, a CONTEXT (not changed).
void wsmod_stack_log_context(const char* reason, const void* context);

/// Call to log the call stack of every other thread in the process, one after another; each is suspended only
/// while it is read. It can take long if a thread cannot be suspended; `detail_thread_id` is always done first
/// in practice because it is the oldest thread.
///
/// @param detail_thread_id  Id of the one thread whose frames are also passed to `visitor`, or 0 for none.
/// @param visitor           Called for each frame of that thread, or nullptr for none.
void wsmod_stack_log_all_threads(uint32_t detail_thread_id, WSModFrameVisitor visitor);

/// Says whether an access violation on the calling thread is the watcher's to log, and what to add about it. It runs
/// inside the exception handler: keep it to reading the watcher's own state.
///
/// @param detail       Receives a short note for the log line (which thread it is, say), or is left empty.
/// @param detail_size  Size of `detail`, in bytes.
/// @return True to log it.
typedef bool WSModCrashFilter(char* detail, size_t detail_size);

/// Call once, from a feature's apply, to have the first access violation that `filter` claims logged as
/// "<owner>: access violation at ...", with the thread, the note, the registers that hold a call's arguments, and the
/// stack. The exception then goes on as it would have: this only logs.
///
/// @param owner   Who watches, for the log (a feature's name; it must live as long as the process).
/// @param filter  Says which access violations are the owner's.
/// @return False if it cannot watch (no room for another watcher, or the handler cannot be added); nothing is logged.
[[nodiscard]] bool wsmod_stack_watch_access_violations(const char* owner, WSModCrashFilter* filter);

#endif
