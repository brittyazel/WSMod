// signal_gate - a manual-reset event's state in 32 bits beside it, so a signal nobody waits for needs no system call.
// Pure C (host-testable).
//
// The game's job system signals a job's done event (SetEvent) while it holds its one global lock, and most of those
// events have no thread waiting on them: under Wine each such SetEvent costs ~20 us (measured 2026-12-19), all of it
// time the lock is held. A gate keeps the event's state itself: a "signalled" flag, how many threads are waiting on the
// real (kernel) event, and whether the real event has ever been signalled. Setting the gate only calls SetEvent when a
// thread is waiting; a waiter registers before it looks at the flag, so a set either sees the waiter (and signals the
// real event) or comes first (and the waiter sees the flag). Every change is one atomic operation on the word, so the
// two are totally ordered.
//
// The word, from the top: 8 bits WSMOD_SIGNAL_GATE_MAGIC (a gated event; any other value = not gated), the signalled
// flag, the "real event used" flag (sticky: once the real event has been signalled, every reset resets it too, so it
// can never stay signalled behind a cleared flag), then the number of threads waiting on the real event.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SIGNAL_GATE_H
#define WSMOD_SIGNAL_GATE_H

#include <stdatomic.h>
#include <stdint.h>

/// A gate: the 32-bit word kept beside the event.
typedef _Atomic uint32_t WSModSignalGate;

#define WSMOD_SIGNAL_GATE_MAGIC 0xa5000000u        ///< the top 8 bits of a gated event's word
#define WSMOD_SIGNAL_GATE_MAGIC_MASK 0xff000000u
#define WSMOD_SIGNAL_GATE_SIGNALED 0x00800000u     ///< the event is signalled
#define WSMOD_SIGNAL_GATE_KERNEL_USED 0x00400000u  ///< the real event has been signalled at least once
#define WSMOD_SIGNAL_GATE_WAITERS 0x003fffffu      ///< threads waiting on the real event (far below 4 million)

/// What a look at a gate (or the start of a wait) says.
typedef enum {
    WSMOD_SIGNAL_GATE_IS_SET,  ///< the event is signalled: done, without the real event
    WSMOD_SIGNAL_GATE_IS_CLEAR, ///< the event is not signalled: done, without the real event
    WSMOD_SIGNAL_GATE_ASK_REAL, ///< ask the real event (wait on it, or look at it)
} WSModSignalGateAnswer;

/// Call once, when the event is made, to gate it.
///
/// @param gate      The event's word.
/// @param signaled  Whether the real event was made signalled.
void wsmod_signal_gate_init(WSModSignalGate* gate, bool signaled);

/// Call once, when the event is made, for an event that is not to be gated: its word then never reads as a gate.
///
/// @param gate  The event's word.
void wsmod_signal_gate_init_ungated(WSModSignalGate* gate);

/// Call to tell whether an event is gated.
///
/// @param gate  The event's word.
/// @return True if wsmod_signal_gate_init made it a gate.
[[nodiscard]] bool wsmod_signal_gate_active(const WSModSignalGate* gate);

/// Call instead of SetEvent: sets the flag.
///
/// @param gate  A gated event's word.
/// @return True if a thread waits on the real event: then call SetEvent on it.
[[nodiscard]] bool wsmod_signal_gate_set(WSModSignalGate* gate);

/// Call instead of SetEvent when the real event is to be signalled whatever the waiters (the feature's off switch, to
/// compare with the game's way): sets the flag and marks the real event used. Then call SetEvent on it.
///
/// @param gate  A gated event's word.
void wsmod_signal_gate_set_always(WSModSignalGate* gate);

/// Call instead of ResetEvent: clears the flag.
///
/// @param gate  A gated event's word.
/// @return True if the real event has ever been signalled: then call ResetEvent on it.
[[nodiscard]] bool wsmod_signal_gate_reset(WSModSignalGate* gate);

/// Call instead of a wait with a timeout of 0 (a look, which never blocks).
///
/// @param gate  A gated event's word.
/// @return IS_SET, IS_CLEAR, or ASK_REAL when the flag is clear but the real event may be signalled (look at it).
[[nodiscard]] WSModSignalGateAnswer wsmod_signal_gate_look(const WSModSignalGate* gate);

/// Call instead of a wait that may block: registers the thread as a waiter, then looks at the flag.
///
/// @param gate  A gated event's word.
/// @return IS_SET (not registered: done), or ASK_REAL: wait on the real event, then call wsmod_signal_gate_wait_end.
[[nodiscard]] WSModSignalGateAnswer wsmod_signal_gate_wait_begin(WSModSignalGate* gate);

/// Call after the wait on the real event that wsmod_signal_gate_wait_begin asked for, however it ended.
///
/// @param gate  A gated event's word.
void wsmod_signal_gate_wait_end(WSModSignalGate* gate);

#endif
