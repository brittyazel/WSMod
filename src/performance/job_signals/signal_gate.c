// signal_gate.c - a manual-reset event kept in 32 bits (see signal_gate.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "signal_gate.h"

/// Writes the mark alone.
void wsmod_signal_gate_init(WSModSignalGate* gate) {
    atomic_store(gate, WSMOD_SIGNAL_GATE_MARK);
}

/// Writes 0, which is not the mark.
void wsmod_signal_gate_init_ungated(WSModSignalGate* gate) {
    atomic_store(gate, 0u);
}

/// Compares the mark.
bool wsmod_signal_gate_active(const WSModSignalGate* gate) {
    return (atomic_load(gate) & WSMOD_SIGNAL_GATE_MARK_MASK) == WSMOD_SIGNAL_GATE_MARK;
}

/// Sets the flag and counts the set in one step; the count is at the top of the word, so what it carries is lost.
bool wsmod_signal_gate_set(WSModSignalGate* gate) {
    uint32_t before = atomic_load(gate);
    while (!atomic_compare_exchange_weak(gate, &before,
                                         (before + WSMOD_SIGNAL_GATE_ONE_SET) | WSMOD_SIGNAL_GATE_SIGNALED)) {}
    return (before & WSMOD_SIGNAL_GATE_WAITERS) != 0;
}

/// Clears the flag.
void wsmod_signal_gate_reset(WSModSignalGate* gate) {
    atomic_fetch_and(gate, ~WSMOD_SIGNAL_GATE_SIGNALED);
}

/// Reads the flag.
bool wsmod_signal_gate_look(const WSModSignalGate* gate) {
    return (atomic_load(gate) & WSMOD_SIGNAL_GATE_SIGNALED) != 0;
}

/// Adds the thread to the waiters and remembers the sets so far, then sleeps until the flag is there or they are more.
bool wsmod_signal_gate_wait(WSModSignalGate* gate, const int32_t timeout_ms, const WSModSignalGateHost* host) {
    if (wsmod_signal_gate_look(gate)) {
        return true;
    }
    const bool limited = timeout_ms >= 0;
    const double end_ms = limited ? host->now_ms() + timeout_ms : 0.0;
    uint32_t seen = atomic_fetch_add(gate, WSMOD_SIGNAL_GATE_ONE_WAITER) + WSMOD_SIGNAL_GATE_ONE_WAITER;
    const uint32_t sets = seen & WSMOD_SIGNAL_GATE_SETS;
    bool signaled;
    for (;;) {
        signaled = (seen & WSMOD_SIGNAL_GATE_SIGNALED) != 0 || (seen & WSMOD_SIGNAL_GATE_SETS) != sets;
        if (signaled) {
            break;
        }
        int32_t left_ms = -1;
        if (limited) {
            const double left = end_ms - host->now_ms();
            if (left <= 0.0) {
                break;
            }
            left_ms = (int32_t)left + 1; // a part of a millisecond counts as one: 0 would not sleep
        }
        host->sleep(gate, seen, left_ms);
        seen = atomic_load(gate);
    }
    atomic_fetch_sub(gate, WSMOD_SIGNAL_GATE_ONE_WAITER);
    return signaled;
}
