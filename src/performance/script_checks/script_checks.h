// script_checks - the interface's scripts run at full speed, not as if a debugger followed them line by line
//
// The interface and the addons are Lua scripts, and the game stops one that runs for over 15 seconds (2.5 for some).
// Lua can only do that through its debug interface: it calls a function of the game's now and then (FUN_1400f45f0),
// which reads the clock. The game asks for that after every 100 instructions (FUN_1400f1a80), but by a mistake of one
// number: what it switches on is Lua's call at every new line of a script (LUA_MASKLINE, 4), for which the 100 means
// nothing, not the one after so many instructions (LUA_MASKCOUNT, 8). So the clock was read about 1,450 times a frame
// in a city, and Lua's interpreter went through its debug step (traceexec) at every single instruction. Here it is
// switched to what was meant, and to every 10,000 instructions: scripts run some hundred million in 15 seconds, so one
// that hangs is stopped as before. One that catches the error (pcall) and goes on gets it again at its next
// instruction, until its handler has ended: the game's way raises it again at the next line. By the profile of
// 2026-12-25 the calls took 0.10 to 0.11 ms of the main thread in every frame, a fifth to a quarter of all the time the
// scripts took (under Wine, where a look at the clock costs about 69 ns; less on Windows).
//
// Experimental, on by default.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SCRIPT_CHECKS_H
#define WSMOD_SCRIPT_CHECKS_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, it logs that and the game
/// runs as before.
extern const WSModFeature wsmod_script_checks_feature;

#endif
