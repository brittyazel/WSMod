// stand_in_log.c - the lines a tested module logs, kept (see stand_in_log.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "stand_in_log.h"

#include "platform/log.h"

#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static atomic_flag g_busy = ATOMIC_FLAG_INIT; ///< A thread is at the rest of these.
static char g_all[8192]; ///< The lines, each with its end.
static size_t g_used; ///< How much of it is.
static char g_last[1024];
static int g_count;

/// Waits for the lines.
static void enter() {
    while (atomic_flag_test_and_set_explicit(&g_busy, memory_order_acquire)) {}
}

/// Lets others at them.
static void leave() {
    atomic_flag_clear_explicit(&g_busy, memory_order_release);
}

/// Keeps the line.
void wsmod_log(const char* format, ...) {
    enter();
    va_list values;
    va_start(values, format);
    vsnprintf(g_last, sizeof g_last, format, values);
    va_end(values);
    const size_t length = strlen(g_last);
    if (g_used + length + 2 <= sizeof g_all) {
        memcpy(g_all + g_used, g_last, length);
        memcpy(g_all + g_used + length, "\n", 2);
        g_used += length + 1;
    }
    g_count++;
    leave();
}

/// As they were put.
const char* stand_in_log_all() {
    return g_all;
}

/// The same.
const char* stand_in_log_last() {
    return g_last;
}

/// Reads the count.
int stand_in_log_count() {
    enter();
    const int count = g_count;
    leave();
    return count;
}

/// Empties all of it.
void stand_in_log_clear() {
    enter();
    g_all[0] = '\0';
    g_used = 0;
    g_last[0] = '\0';
    g_count = 0;
    leave();
}
