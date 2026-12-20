// signal_gate.c - a manual-reset event's state in 32 bits beside it (see signal_gate.h)
//
// Every change is a sequentially consistent read-modify-write of the one word, so sets, resets and waiters'
// registrations happen in one order that all threads agree on.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "signal_gate.h"

/// Marks the word a gate, with the flag and "real event used" set if the real event was made signalled.
void wsmod_signal_gate_init(WSModSignalGate* gate, const bool signaled) {
    const uint32_t state = signaled ? WSMOD_SIGNAL_GATE_SIGNALED | WSMOD_SIGNAL_GATE_KERNEL_USED : 0u;
    atomic_store(gate, WSMOD_SIGNAL_GATE_MAGIC | state);
}

/// Writes 0, which never reads as a gate.
void wsmod_signal_gate_init_ungated(WSModSignalGate* gate) {
    atomic_store(gate, 0u);
}

/// Compares the word's top 8 bits with the magic.
bool wsmod_signal_gate_active(const WSModSignalGate* gate) {
    return (atomic_load(gate) & WSMOD_SIGNAL_GATE_MAGIC_MASK) == WSMOD_SIGNAL_GATE_MAGIC;
}

/// Sets the flag; if a waiter was registered before, marks the real event used before the caller signals it.
bool wsmod_signal_gate_set(WSModSignalGate* gate) {
    const uint32_t before = atomic_fetch_or(gate, WSMOD_SIGNAL_GATE_SIGNALED);
    if ((before & WSMOD_SIGNAL_GATE_WAITERS) == 0) {
        return false;
    }
    atomic_fetch_or(gate, WSMOD_SIGNAL_GATE_KERNEL_USED);
    return true;
}

/// Sets the flag and "used" in one step, so a reset after it resets the real event the caller signals next.
void wsmod_signal_gate_set_always(WSModSignalGate* gate) {
    atomic_fetch_or(gate, WSMOD_SIGNAL_GATE_SIGNALED | WSMOD_SIGNAL_GATE_KERNEL_USED);
}

/// Clears the flag; the real event needs a reset only if it was ever signalled ("used" stays set).
bool wsmod_signal_gate_reset(WSModSignalGate* gate) {
    const uint32_t before = atomic_fetch_and(gate, ~WSMOD_SIGNAL_GATE_SIGNALED);
    return (before & WSMOD_SIGNAL_GATE_KERNEL_USED) != 0;
}

/// The flag answers when it is set, or when the real event was never signalled; otherwise the real event may be
/// signalled after a reset raced a set, so it is asked.
WSModSignalGateAnswer wsmod_signal_gate_look(const WSModSignalGate* gate) {
    const uint32_t state = atomic_load(gate);
    if ((state & WSMOD_SIGNAL_GATE_SIGNALED) != 0) {
        return WSMOD_SIGNAL_GATE_IS_SET;
    }
    return (state & WSMOD_SIGNAL_GATE_KERNEL_USED) != 0 ? WSMOD_SIGNAL_GATE_ASK_REAL : WSMOD_SIGNAL_GATE_IS_CLEAR;
}

/// Registers first, then reads the flag from the same operation: a set after it sees the waiter.
WSModSignalGateAnswer wsmod_signal_gate_wait_begin(WSModSignalGate* gate) {
    const uint32_t before = atomic_fetch_add(gate, 1u);
    if ((before & WSMOD_SIGNAL_GATE_SIGNALED) != 0) {
        atomic_fetch_sub(gate, 1u);
        return WSMOD_SIGNAL_GATE_IS_SET;
    }
    return WSMOD_SIGNAL_GATE_ASK_REAL;
}

/// Takes the waiter back off.
void wsmod_signal_gate_wait_end(WSModSignalGate* gate) {
    atomic_fetch_sub(gate, 1u);
}
