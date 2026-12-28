// signal_gate - a manual-reset event kept in 32 bits, with nothing of the system's behind it. Pure C (host-testable).
//
// The word has a flag (the event is signalled), how many threads wait, and how many times it was set. Setting it needs
// the system only when a thread waits: a waiter adds itself before it looks at the flag, so a set either sees the
// waiter and wakes it, or comes first and the waiter sees the flag. Every change is one atomic operation on the word,
// so all threads agree on their order.
//
// The sets are counted for the waiters: a system event lets everyone go who waits when it is set, even if it is reset
// at once. A thread that sleeps on a value looks again when it wakes, and would find the flag gone and sleep on. So a
// wait ends as soon as the event has been set since it began, whatever the flag says by then.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SIGNAL_GATE_H
#define WSMOD_SIGNAL_GATE_H

#include <stdatomic.h>
#include <stdint.h>

/// A gate: the word. From the bottom: 4 bits that mark a gate, the flag, 11 bits for the threads that wait (the game
/// has some dozens), and 16 for the sets (which start again at 0 without touching the rest).
typedef _Atomic uint32_t WSModSignalGate;

#define WSMOD_SIGNAL_GATE_MARK 0x0000000au
#define WSMOD_SIGNAL_GATE_MARK_MASK 0x0000000fu
#define WSMOD_SIGNAL_GATE_SIGNALED 0x00000010u
#define WSMOD_SIGNAL_GATE_ONE_WAITER 0x00000020u
#define WSMOD_SIGNAL_GATE_WAITERS 0x0000ffe0u
#define WSMOD_SIGNAL_GATE_ONE_SET 0x00010000u
#define WSMOD_SIGNAL_GATE_SETS 0xffff0000u

/// What a wait needs of the system.
typedef struct {
    /// Sleeps while the word is still `seen`, at most `timeout_ms` (negative: no limit). May return early.
    void (*sleep)(WSModSignalGate* gate, uint32_t seen, int32_t timeout_ms);
    /// A clock, in milliseconds. Asked only for a wait with a limit.
    double (*now_ms)();
} WSModSignalGateHost;

/// Call once, when an event is made, to make its word a gate that is not signalled.
///
/// @param gate  The event's word.
void wsmod_signal_gate_init(WSModSignalGate* gate);

/// Call once, when an event is made that is not to be a gate: its word then never reads as one.
///
/// @param gate  The event's word.
void wsmod_signal_gate_init_ungated(WSModSignalGate* gate);

/// Call to tell whether an event is a gate.
///
/// @param gate  The event's word.
/// @return True if wsmod_signal_gate_init made it one.
[[nodiscard]] bool wsmod_signal_gate_active(const WSModSignalGate* gate);

/// Call to signal the event.
///
/// @param gate  The gate.
/// @return True if a thread waits: then wake those that sleep on the word. It may be freed by then; only its address
///         is needed.
[[nodiscard]] bool wsmod_signal_gate_set(WSModSignalGate* gate);

/// Call to take the signal back.
///
/// @param gate  The gate.
void wsmod_signal_gate_reset(WSModSignalGate* gate);

/// Call to look whether the event is signalled.
///
/// @param gate  The gate.
/// @return It.
[[nodiscard]] bool wsmod_signal_gate_look(const WSModSignalGate* gate);

/// Call to wait until the event is signalled, or was since this began.
///
/// @param gate        The gate; it must stay until this returns.
/// @param timeout_ms  The longest wait, in milliseconds; negative: no limit.
/// @param host        What the wait needs.
/// @return False if the time ran out first.
[[nodiscard]] bool wsmod_signal_gate_wait(WSModSignalGate* gate, int32_t timeout_ms, const WSModSignalGateHost* host);

#endif
