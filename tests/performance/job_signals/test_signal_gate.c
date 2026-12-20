// test_signal_gate.c - host unit tests of `job_signals`'s `signal_gate`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// The gate stands in front of a system event; here a fake one (a mutex, a condition variable and a flag: a
// manual-reset event) plays that part, and the helpers below do what job_signals' detours do with the game's.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/job_signals/signal_gate.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <time.h>

/// A manual-reset event, as the system keeps one.
typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t changed;
    bool signaled;
    atomic_uint sets; ///< how many times it was signalled (the system calls the gate did not save)
} FakeEvent;

/// Makes a fake event, not signalled.
///
/// @param event  The event.
static void fake_init(FakeEvent* event) {
    pthread_mutex_init(&event->lock, nullptr);
    pthread_cond_init(&event->changed, nullptr);
    event->signaled = false;
    atomic_store(&event->sets, 0);
}

/// Frees a fake event's mutex and condition variable.
///
/// @param event  The event.
static void fake_free(FakeEvent* event) {
    pthread_cond_destroy(&event->changed);
    pthread_mutex_destroy(&event->lock);
}

/// SetEvent: signals the event and wakes every waiter.
///
/// @param event  The event.
static void fake_set(FakeEvent* event) {
    pthread_mutex_lock(&event->lock);
    event->signaled = true;
    atomic_fetch_add(&event->sets, 1);
    pthread_cond_broadcast(&event->changed);
    pthread_mutex_unlock(&event->lock);
}

/// ResetEvent.
///
/// @param event  The event.
static void fake_reset(FakeEvent* event) {
    pthread_mutex_lock(&event->lock);
    event->signaled = false;
    pthread_mutex_unlock(&event->lock);
}

/// WaitForSingleObject: waits until the event is signalled or the timeout passes (0 = only look).
///
/// @param event       The event.
/// @param timeout_ms  The longest wait, in milliseconds.
/// @return True if the event was signalled.
static bool fake_wait(FakeEvent* event, const uint32_t timeout_ms) {
    struct timespec until;
    timespec_get(&until, TIME_UTC); // the clock pthread_cond_timedwait counts on by default
    until.tv_sec += timeout_ms / 1000;
    until.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
    if (until.tv_nsec >= 1000000000L) {
        until.tv_sec++;
        until.tv_nsec -= 1000000000L;
    }
    pthread_mutex_lock(&event->lock);
    while (!event->signaled && timeout_ms != 0) {
        if (pthread_cond_timedwait(&event->changed, &event->lock, &until) != 0) {
            break;
        }
    }
    const bool signaled = event->signaled;
    pthread_mutex_unlock(&event->lock);
    return signaled;
}

/// What job_signals' set detour does.
///
/// @param gate   The gate.
/// @param event  The event behind it.
static void gated_set(WSModSignalGate* gate, FakeEvent* event) {
    if (wsmod_signal_gate_set(gate)) {
        fake_set(event);
    }
}

/// What job_signals' reset detour does.
///
/// @param gate   The gate.
/// @param event  The event behind it.
static void gated_reset(WSModSignalGate* gate, FakeEvent* event) {
    if (wsmod_signal_gate_reset(gate)) {
        fake_reset(event);
    }
}

/// What job_signals' wait detour does.
///
/// @param gate        The gate.
/// @param event       The event behind it.
/// @param timeout_ms  The timeout (0 = only look).
/// @return True if the event is signalled.
static bool gated_wait(WSModSignalGate* gate, FakeEvent* event, const uint32_t timeout_ms) {
    if (timeout_ms == 0) {
        const WSModSignalGateAnswer answer = wsmod_signal_gate_look(gate);
        if (answer != WSMOD_SIGNAL_GATE_ASK_REAL) {
            return answer == WSMOD_SIGNAL_GATE_IS_SET;
        }
        return fake_wait(event, 0);
    }
    if (wsmod_signal_gate_wait_begin(gate) == WSMOD_SIGNAL_GATE_IS_SET) {
        return true;
    }
    const bool signaled = fake_wait(event, timeout_ms);
    wsmod_signal_gate_wait_end(gate);
    return signaled;
}

/// One thread at a time: a set with no waiter needs no system call, a set after a waiter registered does, a reset
/// resets the system's event only once it has been signalled, and a look answers from the flag when it can.
static void test_one_thread() {
    WSModSignalGate gate;
    wsmod_signal_gate_init_ungated(&gate);
    CHECK(!wsmod_signal_gate_active(&gate));
    atomic_store(&gate, 0x12345678u);
    CHECK(!wsmod_signal_gate_active(&gate));

    wsmod_signal_gate_init(&gate, false);
    CHECK(wsmod_signal_gate_active(&gate));
    CHECK(wsmod_signal_gate_look(&gate) == WSMOD_SIGNAL_GATE_IS_CLEAR);
    CHECK(!wsmod_signal_gate_set(&gate));
    CHECK(wsmod_signal_gate_look(&gate) == WSMOD_SIGNAL_GATE_IS_SET);
    CHECK(wsmod_signal_gate_wait_begin(&gate) == WSMOD_SIGNAL_GATE_IS_SET);
    CHECK(!wsmod_signal_gate_reset(&gate));
    CHECK(wsmod_signal_gate_look(&gate) == WSMOD_SIGNAL_GATE_IS_CLEAR);
    CHECK((atomic_load(&gate) & WSMOD_SIGNAL_GATE_WAITERS) == 0);

    // a waiter registers, then the set: the system's event is signalled and stays "used"
    CHECK(wsmod_signal_gate_wait_begin(&gate) == WSMOD_SIGNAL_GATE_ASK_REAL);
    CHECK(wsmod_signal_gate_set(&gate));
    wsmod_signal_gate_wait_end(&gate);
    CHECK(wsmod_signal_gate_reset(&gate));
    CHECK(wsmod_signal_gate_look(&gate) == WSMOD_SIGNAL_GATE_ASK_REAL);
    CHECK(!wsmod_signal_gate_set(&gate));
    CHECK(wsmod_signal_gate_look(&gate) == WSMOD_SIGNAL_GATE_IS_SET);
    CHECK(wsmod_signal_gate_reset(&gate));
    CHECK((atomic_load(&gate) & WSMOD_SIGNAL_GATE_MAGIC_MASK) == WSMOD_SIGNAL_GATE_MAGIC);

    // signalled whatever the waiters (the off switch): the real event is used, so the next reset reaches it
    wsmod_signal_gate_init(&gate, false);
    wsmod_signal_gate_set_always(&gate);
    CHECK(wsmod_signal_gate_look(&gate) == WSMOD_SIGNAL_GATE_IS_SET);
    CHECK(wsmod_signal_gate_wait_begin(&gate) == WSMOD_SIGNAL_GATE_IS_SET);
    CHECK(wsmod_signal_gate_reset(&gate));
    CHECK(wsmod_signal_gate_look(&gate) == WSMOD_SIGNAL_GATE_ASK_REAL);

    // made signalled: the system's event is signalled too, so a reset must reach it
    wsmod_signal_gate_init(&gate, true);
    CHECK(wsmod_signal_gate_look(&gate) == WSMOD_SIGNAL_GATE_IS_SET);
    CHECK(wsmod_signal_gate_reset(&gate));
}

/// The reused-job pattern, many rounds: a worker marks round r done and signals; the waiter waits (blocking, or by
/// looking again and again), checks the round it was woken for is done, resets and starts the next round.
static constexpr uint32_t ROUNDS = 40000;

/// What the two threads of test_reused_job share.
typedef struct {
    WSModSignalGate gate;
    FakeEvent event;
    atomic_uint started; ///< the round the waiter has started
    atomic_uint done;    ///< the round the worker has finished
    atomic_uint early;   ///< waits that returned before their round was done
    atomic_uint missed;  ///< waits that timed out although their round was done (a lost signal)
} ReusedJob;

/// The worker: for each round, waits for the start, sometimes dawdles, marks the round done and signals.
///
/// @param argument  The ReusedJob.
/// @return nullptr.
static void* reused_job_worker(void* argument) {
    ReusedJob* job = argument;
    uint32_t noise = 12345u;
    for (uint32_t round = 1; round <= ROUNDS; round++) {
        while (atomic_load(&job->started) != round) {
        }
        noise = noise * 1103515245u + 12345u;
        for (uint32_t spin = (noise >> 16) % 2000u; spin > 0; spin--) {
            atomic_signal_fence(memory_order_seq_cst);
        }
        atomic_store(&job->done, round);
        gated_set(&job->gate, &job->event);
    }
    return nullptr;
}

/// The waiter (the test's own thread): starts each round, waits for it, checks it, resets.
///
/// @param job  The shared state; the worker runs alongside.
static void reused_job_waiter(ReusedJob* job) {
    for (uint32_t round = 1; round <= ROUNDS; round++) {
        atomic_store(&job->started, round);
        bool signaled;
        if (round % 3 == 0) {
            // looks only: the round is marked done just before its signal, so once it is done, give the signal up
            // to 2 s to show
            const time_t give_up_after = time(nullptr) + 2;
            do {
                signaled = gated_wait(&job->gate, &job->event, 0);
            } while (!signaled && (atomic_load(&job->done) != round || time(nullptr) <= give_up_after));
            if (!signaled) {
                atomic_fetch_add(&job->missed, 1);
            }
        }
        else {
            signaled = gated_wait(&job->gate, &job->event, 2000);
            if (!signaled) {
                atomic_fetch_add(&job->missed, 1);
            }
        }
        if (signaled && atomic_load(&job->done) != round) {
            atomic_fetch_add(&job->early, 1);
        }
        while (atomic_load(&job->done) != round) {
        }
        gated_reset(&job->gate, &job->event);
    }
}

/// Runs the reused-job pattern: no wait may end before its round is done, none may sleep through its signal, and
/// both kinds of set (with and without a waiter) must have happened.
static void test_reused_job() {
    static ReusedJob job;
    wsmod_signal_gate_init(&job.gate, false);
    fake_init(&job.event);
    atomic_store(&job.started, 0);
    atomic_store(&job.done, 0);
    atomic_store(&job.early, 0);
    atomic_store(&job.missed, 0);

    pthread_t worker;
    CHECK(pthread_create(&worker, nullptr, reused_job_worker, &job) == 0);
    reused_job_waiter(&job);
    pthread_join(worker, nullptr);

    CHECK(atomic_load(&job.early) == 0);
    CHECK(atomic_load(&job.missed) == 0);
    const uint32_t real_sets = atomic_load(&job.event.sets);
    CHECK(real_sets > 0 && real_sets < ROUNDS);
    CHECK((atomic_load(&job.gate) & WSMOD_SIGNAL_GATE_WAITERS) == 0);
    fake_free(&job.event);
}

/// What the threads of test_set_and_reset_race share.
typedef struct {
    WSModSignalGate gate;
    FakeEvent event;
    atomic_bool go;
} Race;

/// Sets the event once, as soon as `go` is raised.
///
/// @param argument  The Race.
/// @return nullptr.
static void* race_setter(void* argument) {
    Race* race = argument;
    while (!atomic_load(&race->go)) {
    }
    gated_set(&race->gate, &race->event);
    return nullptr;
}

/// A set and a reset at the same moment, with a waiter registered so the set reaches the system's event (the game
/// never does this: both are under its lock; the gate must still end consistent). Whatever order they took, a reset
/// once both are over must leave the event not signalled, by a look and by a wait.
static void test_set_and_reset_race() {
    static Race race;
    uint32_t wrong = 0;
    for (int attempt = 0; attempt < 3000; attempt++) {
        wsmod_signal_gate_init(&race.gate, false);
        fake_init(&race.event);
        atomic_store(&race.go, false);
        CHECK(wsmod_signal_gate_wait_begin(&race.gate) == WSMOD_SIGNAL_GATE_ASK_REAL); // a waiter, never woken here
        pthread_t setter;
        CHECK(pthread_create(&setter, nullptr, race_setter, &race) == 0);
        atomic_store(&race.go, true);
        gated_reset(&race.gate, &race.event);
        pthread_join(setter, nullptr);
        wsmod_signal_gate_wait_end(&race.gate);

        gated_reset(&race.gate, &race.event);
        if (gated_wait(&race.gate, &race.event, 0) || gated_wait(&race.gate, &race.event, 1)) {
            wrong++;
        }
        fake_free(&race.event);
    }
    CHECK(wrong == 0);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_one_thread();
    test_reused_job();
    test_set_and_reset_race();
    return check_report();
}
