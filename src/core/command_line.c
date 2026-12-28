// command_line.c - the command-line step chain
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "command_line.h"

#include "../platform/game/command_line.h"
#include "../platform/log.h"
#include "../platform/process.h"
#include "../utils/cmdline.h"

#include <string.h>
#include <wchar.h>

static constexpr int MAX_STEPS = 8;
static constexpr int MAX_COMMAND_LINE = 2048; // Windows' own limit is 32767; the game's arguments are far shorter

static WSModCommandLineStep g_steps[MAX_STEPS];
static int g_step_count;

/// Adds a step to the end of the chain.
bool wsmod_command_line_add_step(const WSModCommandLineStep step) {
    if (g_step_count >= MAX_STEPS) {
        return false;
    }
    g_steps[g_step_count++] = step;
    return true;
}

/// Runs the steps over the real command line.
///
/// @param spare  Receives a second buffer of MAX_COMMAND_LINE characters, which is free to use.
/// @return The line they make; nullptr if the real one is too long.
static const wchar_t* run_steps(wchar_t** spare) {
    static wchar_t buffers[2][MAX_COMMAND_LINE];
    const wchar_t* real = wsmod_process_command_line();
    if (wcslen(real) + 1 > MAX_COMMAND_LINE) {
        wsmod_log("command line: too long, left unchanged");
        return nullptr;
    }
    wcscpy(buffers[0], real);
    int current = 0;
    for (int i = 0; i < g_step_count; i++) {
        if (g_steps[i](buffers[current], buffers[1 - current], MAX_COMMAND_LINE)) {
            current = 1 - current;
        }
        else {
            wsmod_log("command line: a step's result is too long, that step skipped");
        }
    }
    *spare = buffers[1 - current];
    return buffers[current];
}

/// The steps' line, or the real one if that is too long for them.
bool wsmod_command_line_so_far(wchar_t* out, const size_t out_count) {
    wchar_t* spare;
    const wchar_t* line = run_steps(&spare);
    if (!line) {
        line = wsmod_process_command_line();
    }
    const size_t count = wcslen(line) + 1;
    if (count > out_count) {
        return false;
    }
    memcpy(out, line, count * sizeof line[0]);
    return true;
}

/// Runs the steps over the real command line and shows the game the result if it changed.
void wsmod_command_line_commit() {
    if (g_step_count == 0) {
        return;
    }
    wchar_t* spare; // the steps are done with it
    const wchar_t* line = run_steps(&spare);
    if (!line) {
        return;
    }
    if (wcscmp(wsmod_process_command_line(), line) == 0) {
        wsmod_log("command line: already in the form the game expects, left as is");
        return;
    }
    if (wsmod_game_command_line_show(line)) {
        wsmod_cmdline_hide_secrets(line, spare, MAX_COMMAND_LINE);
        wsmod_log("command line: the game will see: %ls", spare);
    }
    else {
        wsmod_log("command line: could not be overridden, left unchanged");
    }
}
