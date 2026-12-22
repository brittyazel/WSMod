// agent.c - the agent: a WSMod mod that drives the game through an automated test run (see mods/agent/README.md)
//
// mods/agent/test_launcher.py puts agent.dll in the wsmod/mods/ folder of the client view it makes for
// a run, and WSMod loads it like any mod. It is never part of a release, and WSMod itself has no testing code: the
// launcher does the setting up, and this mod does only what has to happen inside the game. In WSModInit it:
//
//   1. takes the run's throwaway account out of the environment (WSMOD_TEST_ACCOUNT, WSMOD_TEST_PASSWORD), so
//      nothing the game starts inherits it; it is never logged, and is wiped once nothing needs it;
//   2. installs the connection guard (connection_guard.h): from then on the game connects only to the networks the
//      agent was built with (loopback, unless mods/agent/networks.local widens it), so a run cannot reach a live
//      server;
//   3. logs "agent: stage <name>" as the run moves on, which the launcher reads.
//
// Without an account, or when the guard cannot be installed, it ends the game before the game's own code runs (exit
// code 70), so nothing connects anywhere. Logging in, picking the realm and character (WSMOD_TEST_REALM,
// WSMOD_TEST_CHARACTER), entering the world and taking screenshots are the stages still to build.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../../include/wsmod_api.h"
#include "connection_guard.h"
#include "networks.h"

#include <windows.h>

#include <stdio.h>

// set by mods/agent/meson.build (loopback, or mods/agent/networks.local); an agent must say where the game may connect
#ifndef AGENT_NETWORKS
#error "the agent needs AGENT_NETWORKS (set by mods/agent/meson.build)"
#endif

/// The agent's version, which the launcher reads with the mark below.
#define AGENT_VERSION "1"
/// The game's exit code when the agent refuses a run.
#define EXIT_REFUSED 70
/// Longest account name or password, including the terminator.
#define MAX_CREDENTIAL 128
/// Longest realm or character name, including the terminator.
#define MAX_NAME 64

/// What the launcher looks for in the DLL to tell the agent from any other file: "wsmod-agent <version>".
[[gnu::used]] static const char AGENT_MARK[] = "wsmod-agent " AGENT_VERSION;

static const WSModApi* g_api;
static char g_account[MAX_CREDENTIAL];
static char g_password[MAX_CREDENTIAL];
static char g_realm[MAX_NAME];
static char g_character[MAX_NAME];

/// Sets every byte of a buffer to zero through a volatile pointer, so the compiler cannot leave the writes out as it
/// may for a buffer that is not read again.
///
/// @param buffer  The buffer.
/// @param size    Its size, in bytes.
static void wipe(char* buffer, const size_t size) {
    volatile char* byte = buffer;
    for (size_t i = 0; i < size; i++) {
        byte[i] = 0;
    }
}

/// Reads an environment variable and removes it from the process's environment block, so nothing started later
/// inherits it. It is removed even when it does not fit.
///
/// @param name      The variable.
/// @param out       Receives its value; wiped if it does not fit.
/// @param out_size  Size of `out`, in bytes.
/// @return False if it is not set, is empty, or does not fit.
static bool take_environment(const char* name, char* out, const size_t out_size) {
    const DWORD length = GetEnvironmentVariableA(name, out, (DWORD)out_size);
    SetEnvironmentVariableA(name, nullptr);
    // 0 is unset (or empty); a length of out_size or more is the size the value would need, so it did not fit
    if (length == 0 || length >= out_size) {
        wipe(out, out_size);
        return false;
    }
    return true;
}

/// Wipes the account.
static void forget_account() {
    wipe(g_account, sizeof g_account);
    wipe(g_password, sizeof g_password);
}

/// Refuses the run: logs why, wipes the account, and ends the game at once, before its own code runs.
///
/// @param reason  Why.
[[noreturn]] static void refuse(const char* reason) {
    forget_account();
    g_api->log("agent: stage refused: %s; ending the game", reason);
    TerminateProcess(GetCurrentProcess(), EXIT_REFUSED);
    ExitProcess(EXIT_REFUSED);
}

/// Takes the account and the run's names, installs the connection guard, and reports the stage the run is at.
///
/// @param api  The loader's API.
/// @return True; a run the agent cannot start ends the game instead.
WSMOD_EXPORT bool WSModInit(const WSModApi* api) {
    g_api = api;
    api->log("agent: version %s; the game may connect only to %s", AGENT_VERSION, AGENT_NETWORKS);

    // 1. the account, out of the environment before anything else can start
    const bool account = take_environment("WSMOD_TEST_ACCOUNT", g_account, sizeof g_account);
    const bool password = take_environment("WSMOD_TEST_PASSWORD", g_password, sizeof g_password);
    if (!account || !password) {
        refuse("no account from the launcher (WSMOD_TEST_ACCOUNT and WSMOD_TEST_PASSWORD)");
    }
    take_environment("WSMOD_TEST_REALM", g_realm, sizeof g_realm);
    take_environment("WSMOD_TEST_CHARACTER", g_character, sizeof g_character);

    // 2. the guard, so nothing the game opens leaves the allowed networks
    if (!WSMOD_API_HAS(api, hook_install_api) || !api->hook_install_api) {
        refuse("this WSMod has no hook_install_api (it is older than the agent)");
    }
    AgentNetwork networks[AGENT_MAX_NETWORKS];
    size_t count = 0;
    char problem[160];
    if (!agent_networks_parse(AGENT_NETWORKS, networks, AGENT_MAX_NETWORKS, &count, problem, sizeof problem)) {
        char reason[256];
        snprintf(reason, sizeof reason, "the agent's network list is bad: %s", problem);
        refuse(reason);
    }
    if (!agent_connection_guard_install(api, networks, count)) {
        refuse("cannot guard the game's connections");
    }
    api->log("agent: guard: connections go only to the allowed networks");
    api->log("agent: realm %s, character %s", g_realm[0] ? g_realm : "(none named)",
             g_character[0] ? g_character : "(none named)");

    // 3. the login stage is not built yet: nothing will use the account, so it is not kept
    forget_account();
    api->log("agent: stage game_starting: the login stage is not built yet");
    return true;
}
