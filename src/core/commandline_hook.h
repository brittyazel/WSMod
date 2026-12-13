/*
 * commandline_hook - makes the game see a different command line.
 *
 * Hooks kernel32!GetCommandLineW. Only calls made from inside the game image get the rewritten
 * line; Windows and other DLLs still see the real one. See cmdline.h for the rewrite rules.
 */
#ifndef WSMOD_COMMANDLINE_HOOK_H
#define WSMOD_COMMANDLINE_HOOK_H

#include <stdbool.h>
#include <wchar.h>

/* Rewrites the process command line now and installs the hook. `wanted_args` is the argument
 * string the game should receive when it was started with a program name. */
bool wsmod_commandline_hook_install(const wchar_t *wanted_args);

#endif
