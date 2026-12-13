/*
 * cmdline - decides what command line the game should see. Pure C (host-testable).
 *
 * WildStar64.exe passes GetCommandLineW() to CommandLineToArgvW and expects argv[0] to be
 * "/auth": the retail launcher starts it with NO program name in front. Started the normal
 * Windows way (program name first), it falls into launcher mode instead. So:
 *
 *   original                                   result
 *   /auth host /lang en                        unchanged (already the retail form)
 *   "C:\...\WildStar64.exe"                    <wanted>
 *   WildStar64.exe /auth other                 /auth other        (explicit arguments win)
 *   WildStar64.exe /foo                        <wanted> /foo      (extra arguments are kept)
 */
#ifndef WSMOD_CMDLINE_H
#define WSMOD_CMDLINE_H

#include <stdbool.h>
#include <stddef.h>
#include <wchar.h>

/* Writes the command line the game should see into `out`. False if it does not fit. */
bool wsmod_cmdline_rewrite(const wchar_t *original, const wchar_t *wanted, wchar_t *out, size_t out_count);

#endif
