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

/// Runs the steps over the real command line and shows the game the result if it changed.
void wsmod_command_line_commit() {
    if (g_step_count == 0) {
        return;
    }
    static wchar_t buffers[2][MAX_COMMAND_LINE];
    const wchar_t* real = wsmod_process_command_line();
    if (wcslen(real) + 1 > MAX_COMMAND_LINE) {
        wsmod_log("command line: too long, left unchanged");
        return;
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
    if (wcscmp(real, buffers[current]) == 0) {
        wsmod_log("command line: already in the form the game expects, left as is");
        return;
    }
    if (wsmod_game_command_line_show(buffers[current])) {
        wchar_t* shown = buffers[1 - current]; // the steps are done with it
        wsmod_cmdline_hide_secrets(buffers[current], shown, MAX_COMMAND_LINE);
        wsmod_log("command line: the game will see: %ls", shown);
    }
    else {
        wsmod_log("command line: could not be overridden, left unchanged");
    }
}
