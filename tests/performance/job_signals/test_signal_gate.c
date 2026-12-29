// test_signal_gate.c - host unit tests of `job_signals`' `signal_gate`
//
// The threads here really sleep: on a futex, which is what WaitOnAddress is under Wine. Built with AddressSanitizer and
// UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#define _GNU_SOURCE // syscall, clock_gettime

#include "support/check.h"
#include "performance/job_signals/signal_gate.h"

#include <linux/futex.h>
#include <pthread.h>
#include <stdlib.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

static atomic_uint g_sleeps; ///< Threads that went to sleep.

/// Sleeps on the word.
///
/// @param gate        It.
/// @param seen        What it was.
/// @param timeout_ms  The longest sleep; negative: no limit.
static void futex_sleep(WSModSignalGate* gate, const uint32_t seen, const int32_t timeout_ms) {
    const struct timespec limit = {.tv_sec = timeout_ms / 1000, .tv_nsec = timeout_ms % 1000 * 1000000L};
    atomic_fetch_add(&g_sleeps, 1);
    (void)syscall(SYS_futex, gate, FUTEX_WAIT_PRIVATE, seen, timeout_ms < 0 ? nullptr : &limit, nullptr, 0);
}

/// Wakes all who sleep on a word.
///
/// @param gate  It.
static void futex_wake(WSModSignalGate* gate) {
    (void)syscall(SYS_futex, gate, FUTEX_WAKE_PRIVATE, 1 << 30, nullptr, nullptr, 0);
}

/// A clock.
///
/// @return Milliseconds.
static double now_ms() {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)now.tv_sec * 1000.0 + (double)now.tv_nsec / 1000000.0;
}

static const WSModSignalGateHost HOST = {.sleep = futex_sleep, .now_ms = now_ms};

/// What job_signals' set does.
///
/// @param gate  The gate.
/// @return Whether anyone was woken.
static bool set(WSModSignalGate* gate) {
    const bool waited_for = wsmod_signal_gate_set(gate);
    if (waited_for) {
        futex_wake(gate);
    }
    return waited_for;
}

/// How many threads wait at a gate.
///
/// @param gate  The gate.
/// @return It.
static uint32_t waiters(const WSModSignalGate* gate) {
    return (atomic_load(gate) & WSMOD_SIGNAL_GATE_WAITERS) / WSMOD_SIGNAL_GATE_ONE_WAITER;
}

/// One thread: signaled, taken back, looked at, and waits that end at once or when their time is up.
static void test_one_thread() {
    WSModSignalGate gate;
    wsmod_signal_gate_init_ungated(&gate);
    CHECK(!wsmod_signal_gate_active(&gate));
    wsmod_signal_gate_init(&gate);
    CHECK(wsmod_signal_gate_active(&gate) && !wsmod_signal_gate_look(&gate));
    CHECK(!set(&gate)); // nobody to wake
    CHECK(wsmod_signal_gate_look(&gate));
    CHECK(!set(&gate)); // again: stays
    CHECK(wsmod_signal_gate_wait(&gate, -1, &HOST) && wsmod_signal_gate_wait(&gate, 5, &HOST));
    CHECK(atomic_load(&g_sleeps) == 0);
    wsmod_signal_gate_reset(&gate);
    CHECK(!wsmod_signal_gate_look(&gate));
    const double start = now_ms();
    CHECK(!wsmod_signal_gate_wait(&gate, 30, &HOST));
    const double took = now_ms() - start;
    CHECK(took >= 30.0 && took < 1000.0);
    CHECK(waiters(&gate) == 0);
}

/// The count of the sets starts again at 0 without touching the rest of the word.
static void test_many_sets() {
    WSModSignalGate gate;
    wsmod_signal_gate_init(&gate);
    atomic_fetch_add(&gate, 3 * WSMOD_SIGNAL_GATE_ONE_WAITER);
    for (uint32_t i = 0; i < 70000; i++) {
        CHECK(wsmod_signal_gate_set(&gate));
        wsmod_signal_gate_reset(&gate);
    }
    CHECK(wsmod_signal_gate_active(&gate) && !wsmod_signal_gate_look(&gate) && waiters(&gate) == 3);
    CHECK((atomic_load(&gate) & WSMOD_SIGNAL_GATE_SETS) / WSMOD_SIGNAL_GATE_ONE_SET == 70000 % 65536);
}

/// How many threads wait at once in test_set_and_reset, and how often it is done.
enum { SLEEPERS = 4, PULSES = 3000 };

/// What the threads of test_set_and_reset share.
typedef struct {
    WSModSignalGate gate;
    atomic_uint released; ///< Waits that ended signaled.
    atomic_uint lost; ///< Waits that ran out of time.
} Pulse;

/// Waits once.
///
/// @param argument  The Pulse.
/// @return nullptr.
static void* pulse_waiter(void* argument) {
    Pulse* pulse = argument;
    atomic_fetch_add(wsmod_signal_gate_wait(&pulse->gate, 3000, &HOST) ? &pulse->released : &pulse->lost, 1);
    return nullptr;
}

/// An event that is set and reset at once lets everyone go who waited, as the system's does: a job that is used again
/// is reset by the first who sees it done.
static void test_set_and_reset() {
    static Pulse pulse;
    wsmod_signal_gate_init(&pulse.gate);
    for (uint32_t round = 0; round < PULSES && atomic_load(&pulse.lost) == 0; round++) {
        pthread_t threads[SLEEPERS];
        for (size_t i = 0; i < SLEEPERS; i++) {
            CHECK(pthread_create(&threads[i], nullptr, pulse_waiter, &pulse) == 0);
        }
        while (waiters(&pulse.gate) != SLEEPERS) {}
        CHECK(wsmod_signal_gate_set(&pulse.gate));
        wsmod_signal_gate_reset(&pulse.gate); // before anyone is woken
        futex_wake(&pulse.gate);
        for (size_t i = 0; i < SLEEPERS; i++) {
            pthread_join(threads[i], nullptr);
        }
    }
    CHECK(atomic_load(&pulse.lost) == 0);
    CHECK(atomic_load(&pulse.released) == SLEEPERS * PULSES);
    CHECK(waiters(&pulse.gate) == 0);
}

/// The rounds of test_reused_job.
static constexpr uint32_t ROUNDS = 200000;

/// What the two threads of test_reused_job share.
typedef struct {
    WSModSignalGate gate;
    atomic_uint started; ///< the round the waiter has started
    atomic_uint done; ///< the round the worker has finished
    uint32_t woken; ///< rounds in which the worker found someone waiting
} ReusedJob;

/// The worker: for each round, waits for the start, sometimes dawdles, marks the round done, and signals.
///
/// @param argument  The ReusedJob.
/// @return nullptr.
static void* reused_job_worker(void* argument) {
    ReusedJob* job = argument;
    uint32_t noise = 12345u;
    for (uint32_t round = 1; round <= ROUNDS; round++) {
        while (atomic_load(&job->started) != round) {}
        noise = noise * 1103515245u + 12345u;
        for (uint32_t spin = (noise >> 16) % 2000u; spin > 0; spin--) {
            atomic_signal_fence(memory_order_seq_cst);
        }
        atomic_store(&job->done, round);
        job->woken += set(&job->gate);
    }
    return nullptr;
}

/// A job that is used again and again: whoever waits checks that the round is done, takes the signal back, and starts
/// the next. No wait may end before its round is done, and none may sleep through its signal.
static void test_reused_job() {
    static ReusedJob job;
    wsmod_signal_gate_init(&job.gate);
    pthread_t worker;
    CHECK(pthread_create(&worker, nullptr, reused_job_worker, &job) == 0);
    uint32_t early = 0;
    uint32_t missed = 0;
    for (uint32_t round = 1; round <= ROUNDS; round++) {
        atomic_store(&job.started, round);
        bool signaled = false;
        if (round % 3 == 0) {
            const double give_up_at = now_ms() + 3000.0;
            while (!signaled && now_ms() < give_up_at) {
                signaled = wsmod_signal_gate_look(&job.gate);
            }
        }
        else {
            signaled = wsmod_signal_gate_wait(&job.gate, round % 3 == 1 ? 3000 : -1, &HOST);
        }
        if (!signaled) {
            missed++;
        }
        if (signaled && atomic_load(&job.done) != round) {
            early++;
        }
        while (atomic_load(&job.done) != round) {}
        wsmod_signal_gate_reset(&job.gate);
    }
    pthread_join(worker, nullptr);
    CHECK(early == 0);
    CHECK(missed == 0);
    CHECK(job.woken > 0 && job.woken < ROUNDS); // both kinds of set happened
    CHECK(waiters(&job.gate) == 0);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_one_thread();
    test_many_sets();
    test_set_and_reset();
    test_reused_job();
    return check_report();
}
