/*
 * log - append-only text log, wsmod.log next to the game executable.
 * Each line: local time with milliseconds, thread id, message:
 *   2026-12-12 16:20:31.123 [432] startup: image base 0000000140000000
 *
 * SPDX-License-Identifier: MIT
 * Part of WildStar-Mod-Loader. See the LICENSE file in the repository root.
 */

#ifndef WSMOD_LOG_H
#define WSMOD_LOG_H

/* Chooses the log file (<exe folder>\wsmod.log). Call once, early. */
void wsmod_log_init(void);

/* Appends one line. Never fails the caller: if the file cannot be written, the line is dropped. */
void wsmod_log(const char *format, ...);

#endif
