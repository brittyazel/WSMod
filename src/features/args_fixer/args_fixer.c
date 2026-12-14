// args_fixer.c - removing the program name from the command line the game sees
//
// Adds one step to the command-line chain (core/command_line.h). The step itself is in strip_program_name.c.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "args_fixer.h"

#include "../../core/command_line.h"
#include "../../platform/log.h"
#include "strip_program_name.h"

/// Registers the step. Does nothing else: the line is built and shown once, after every feature has run.
///
/// @param settings  The [args_fixer] section of settings.ini (it has no keys of its own).
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    if (!wsmod_command_line_add_step(wsmod_strip_program_name)) {
        wsmod_log("args_fixer: too many command-line steps, the program name stays");
    }
}

const WSModFeature wsmod_args_fixer_feature = {
        .name = "args_fixer",
        .enabled_by_default = true,
        .description =
        "# The game needs its command line to start with its first argument (such as /auth), not with the\n"
        "# program name. This removes the program name. The game does not start without it.\n",
        .default_settings = nullptr,
        .keys = nullptr,
        .apply = apply,
    };
