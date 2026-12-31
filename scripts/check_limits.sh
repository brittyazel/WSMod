#!/bin/bash
# check_limits.sh - no shared list has fewer places than there are parts of WSMod that ask for one
#
# Usage: scripts/check_limits.sh        (run by `meson test --suite host`)
# Some lists in the platform and the core have a fixed number of places, and who comes last goes without: a feature then
# does nothing, with one line in the log. That happened twice with the listeners of d3d11/hooks as features were added.
# So this counts the calls that take a place, as if every feature were on, against the number of places.
# Exits non-zero and names the list if one is too short.
#
# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

set -uo pipefail
cd "$(dirname "$0")/.."

status=0

# check <file> <name of the number> <function that takes a place>
check() {
    local places calls
    places=$(sed -nE "s/^(#define|(static )?constexpr [a-z0-9_]+) $2 (= )?([0-9]+).*/\4/p" "$1")
    # not the function itself, which starts its line with its type, nor what a comment says
    calls=$(grep -rhE "[^a-z_]$3\(" src --include='*.c' | grep -vE "^(bool|void|\[\[)|^ *//" |
        grep -oE "[^a-z_]$3\(" | wc -l)
    if [ -z "$places" ] || [ "$calls" -eq 0 ]; then
        echo "limits: $2 in $1, or calls of $3, not found: put this script right" >&2
        status=1
    elif [ "$calls" -gt "$places" ]; then
        echo "limits: $calls calls of $3, but $2 in $1 is $places" >&2
        status=1
    else
        echo "$3: $calls of $places places"
    fi
}

check src/platform/d3d11/hooks/hook_state.h WSMOD_D3D11_MAX_LISTENERS wsmod_d3d11_listen
check src/platform/game/messages.h WSMOD_MAX_MESSAGE_OBSERVERS wsmod_game_messages_observe
check src/platform/game/model_points.c MOST_CHANGES wsmod_model_points_change
check src/platform/game/sky_set.c MOST_WATCHERS wsmod_sky_set_watch
check src/platform/stack_trace.c MAX_CRASH_WATCHERS wsmod_stack_watch_access_violations
check src/core/command_line.c MAX_STEPS wsmod_command_line_add_step
exit $status
