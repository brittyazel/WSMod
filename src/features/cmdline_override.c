// cmdline_override.c - shows the game its rewritten command line
//
// Works out the command line the game should see and has it shown that line (the hook itself lives
// in platform/process.c). See cmdline_override.h.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "cmdline_override.h"

#include "../platform/log.h"
#include "../platform/process.h"
#include "cmdline_rewrite.h"

#include <wchar.h>

constexpr int MAX_COMMAND_LINE = 2048; // Windows' own limit is 32767; the game's arguments are far shorter

static wchar_t g_rewritten[MAX_COMMAND_LINE]; // built once, so the pointer the game is given stays valid

// wsmod_cmdline_override_apply: builds the rewritten line from the process's real command line and,
// only if it differs, has the game shown it instead. Returns false, leaving the command line untouched,
// if the result does not fit or the override cannot be installed. `wanted_args` NULL supplements nothing.
bool wsmod_cmdline_override_apply(const wchar_t* wanted_args) {
    const wchar_t* real = wsmod_process_command_line();

    // build the new line now, from the real one, before anything is overridden
    if (!wsmod_cmdline_rewrite(real, wanted_args, g_rewritten, MAX_COMMAND_LINE)) {
        wsmod_log("server: command line too long, left unchanged");
        return false;
    }

    // already what the game expects (e.g. started by an old starter script): nothing to override
    if (wcscmp(real, g_rewritten) == 0) {
        wsmod_log("server: command line already in the form the game expects, left as is");
        return true;
    }

    if (!wsmod_process_override_command_line(g_rewritten)) {
        return false;
    }

    wsmod_log("server: the game will see command line: %ls", g_rewritten);
    return true;
}
