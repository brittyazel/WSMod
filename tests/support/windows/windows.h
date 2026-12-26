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

typedef int32_t LONG;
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

/// Compares two names whatever the size of their letters.
static inline int _wcsicmp(const wchar_t* a, const wchar_t* b) {
    for (;; a++, b++) {
        const int first = *a >= 'A' && *a <= 'Z' ? *a + ('a' - 'A') : *a;
        const int second = *b >= 'A' && *b <= 'Z' ? *b + ('a' - 'A') : *b;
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
