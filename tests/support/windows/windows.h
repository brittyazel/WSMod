// windows.h - as much of Windows' own as the code with threads needs, for the build machine
//
// So that such code can run in a host test with ThreadSanitizer, which MinGW does not have. Only on the include path of
// the tests that ask for it, and built with -fshort-wchar: Windows' characters have 16 bits.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TESTS_WINDOWS_H
#define WSMOD_TESTS_WINDOWS_H

#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>

#define WINAPI
#define FALSE 0
#define THREAD_PRIORITY_BELOW_NORMAL (-1)

typedef int32_t LONG;
typedef int64_t LONG64;
typedef uint32_t DWORD;
typedef void* HANDLE;
typedef DWORD (*LPTHREAD_START_ROUTINE)(void*);
typedef pthread_mutex_t SRWLOCK;
typedef pthread_cond_t CONDITION_VARIABLE;

#define SRWLOCK_INIT PTHREAD_MUTEX_INITIALIZER
#define CONDITION_VARIABLE_INIT PTHREAD_COND_INITIALIZER
#define INFINITE UINT32_MAX

static inline void AcquireSRWLockExclusive(SRWLOCK* lock) {
    (void)pthread_mutex_lock(lock);
}

static inline void ReleaseSRWLockExclusive(SRWLOCK* lock) {
    (void)pthread_mutex_unlock(lock);
}

static inline void SleepConditionVariableSRW(CONDITION_VARIABLE* condition, SRWLOCK* lock,
                                             [[maybe_unused]] const uint32_t ms,
                                             [[maybe_unused]] const uint32_t flags) {
    (void)pthread_cond_wait(condition, lock);
}

static inline void WakeAllConditionVariable(CONDITION_VARIABLE* condition) {
    (void)pthread_cond_broadcast(condition);
}

static inline LONG InterlockedIncrement(volatile LONG* number) {
    return __atomic_add_fetch(number, 1, __ATOMIC_SEQ_CST);
}

static inline LONG InterlockedDecrement(volatile LONG* number) {
    return __atomic_sub_fetch(number, 1, __ATOMIC_SEQ_CST);
}

static inline LONG InterlockedExchange(volatile LONG* number, const LONG value) {
    return __atomic_exchange_n(number, value, __ATOMIC_SEQ_CST);
}

static inline LONG InterlockedCompareExchange(volatile LONG* number, const LONG value, LONG expected) {
    (void)__atomic_compare_exchange_n(number, &expected, value, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}

static inline LONG64 InterlockedExchange64(volatile LONG64* number, const LONG64 value) {
    return __atomic_exchange_n(number, value, __ATOMIC_SEQ_CST);
}

static inline LONG64 InterlockedCompareExchange64(volatile LONG64* number, const LONG64 value, LONG64 expected) {
    (void)__atomic_compare_exchange_n(number, &expected, value, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}

/// The time in milliseconds: a test that needs it says what it is.
uint64_t GetTickCount64();
void Sleep(DWORD ms); // by the test, as the clock is

/// An event that lets one thread through each time it is set.
typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t changed;
    bool set;
} TestEvent;

static inline HANDLE CreateEventW([[maybe_unused]] const void* security, [[maybe_unused]] const int manual,
                                  const int set, [[maybe_unused]] const void* name) {
    TestEvent* event = calloc(1, sizeof *event);
    (void)pthread_mutex_init(&event->lock, nullptr);
    (void)pthread_cond_init(&event->changed, nullptr);
    event->set = set;
    return event;
}

static inline void SetEvent(const HANDLE handle) {
    TestEvent* event = handle;
    (void)pthread_mutex_lock(&event->lock);
    event->set = true;
    (void)pthread_cond_signal(&event->changed);
    (void)pthread_mutex_unlock(&event->lock);
}

static inline DWORD WaitForSingleObject(const HANDLE handle, [[maybe_unused]] const DWORD ms) {
    TestEvent* event = handle;
    (void)pthread_mutex_lock(&event->lock);
    while (!event->set) {
        (void)pthread_cond_wait(&event->changed, &event->lock);
    }
    event->set = false;
    (void)pthread_mutex_unlock(&event->lock);
    return 0;
}

/// What a thread runs, for wsmod_test_run.
typedef struct {
    LPTHREAD_START_ROUTINE loop;
    void* argument;
} TestThread;

static inline void* wsmod_test_run(void* started) {
    const TestThread thread = *(const TestThread*)started;
    free(started);
    (void)thread.loop(thread.argument);
    return nullptr;
}

static inline HANDLE CreateThread([[maybe_unused]] const void* security, [[maybe_unused]] const size_t stack,
                                  const LPTHREAD_START_ROUTINE loop, void* argument,
                                  [[maybe_unused]] const DWORD flags, [[maybe_unused]] DWORD* id) {
    pthread_t thread;
    TestThread* started = malloc(sizeof *started);
    started->loop = loop;
    started->argument = argument;
    if (pthread_create(&thread, nullptr, wsmod_test_run, started) != 0) {
        free(started);
        return nullptr;
    }
    (void)pthread_detach(thread);
    return started; // only whether there is one matters
}

static inline void SetThreadPriority([[maybe_unused]] const HANDLE thread, [[maybe_unused]] const int priority) {}

static inline void CloseHandle([[maybe_unused]] const HANDLE handle) {}

/// Compares two names.
static inline int wsmod_test_compare_names(const wchar_t* left, const wchar_t* right) {
    while (*left != 0 && *left == *right) {
        left++;
        right++;
    }
    return *left - *right;
}

#define wcscmp wsmod_test_compare_names // the build machine's has other characters

/// Compares two names whatever the size of their letters.
static inline int _wcsicmp(const wchar_t* left, const wchar_t* right) {
    for (size_t i = 0;; i++) {
        const int first = left[i] >= 'A' && left[i] <= 'Z' ? left[i] + ('a' - 'A') : left[i];
        const int second = right[i] >= 'A' && right[i] <= 'Z' ? right[i] + ('a' - 'A') : right[i];
        if (first != second || first == 0) {
            return first - second;
        }
    }
}

/// Copies a name, with zeros up to the end of its room.
static inline void wsmod_test_copy_name(wchar_t* to, const wchar_t* from, const size_t room) {
    size_t i = 0;
    for (; i < room && from[i] != 0; i++) {
        to[i] = from[i];
    }
    for (; i < room; i++) {
        to[i] = 0;
    }
}

#define wcsncpy wsmod_test_copy_name // the build machine's has other characters

#endif
