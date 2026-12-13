/*
 * commandline_hook - makes the game see a different command line.
 *
 * Hooks kernel32!GetCommandLineW. Only calls made from inside the game image get the rewritten
 * line; Windows and other DLLs still see the real one. See cmdline.h for the rewrite rules.
 * If the real command line is already in the form the game expects, no hook is installed.
 *
 * SPDX-License-Identifier: MIT
 * Part of WildStar-Mod-Loader. See the LICENSE file in the repository root.
 */

#ifndef WSMOD_COMMANDLINE_HOOK_H
#define WSMOD_COMMANDLINE_HOOK_H

#include <stdbool.h>
#include <wchar.h>

/* Works out the command line the game should see and, if it differs from the real one, installs
 * the hook. `wanted_args` is supplemented when no arguments were given; NULL supplements nothing
 * (normal "/auth ..." arguments after the program name are still made to work). */
bool wsmod_commandline_hook_install(const wchar_t *wanted_args);

#endif
