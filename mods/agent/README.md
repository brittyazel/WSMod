# The agent: automated test runs

The agent runs the WildStar client as an automated test against a Bezgelor server started on the same machine. The
goal: log in with a throwaway account, pick a realm and a character, enter the world, take screenshots and report what
happened. It was asked for by Bezgelor's lead developer, to test the server with the real client.

It is still being built. Today a run gets as far as starting the game with its servers, account and guard in place.
Logging in and everything after it are the next stages (see [What is built](#what-is-built)).

Everything of the agent is in this folder. WSMod itself has no testing code: the agent is a mod that WSMod loads like
any other, and it is never part of a release.

| Path | What |
|---|---|
| `src/` | the mod, `agent.dll`: what has to happen inside the game |
| `test_launcher.py` | everything else: the server, the account, the client view, the Wine prefix, the verdict |
| `test_launcher.example.ini` | the launcher's settings, to copy to `test_launcher.ini` (git ignores that name) |
| `bezgelor_podman.sh` | a throwaway Bezgelor server in podman, which the example settings start and stop |
| `tests/` | the agent's tests: a host unit test and two Wine tests, with their own stand-in game (`probe.c`) |
| `meson.build` | builds the mod and its tests; the top-level `meson.build` includes it with `subdir('mods/agent')` |

Outside this folder there are only the line that includes it (`subdir('mods/agent')` in the top-level `meson.build`),
a row in WSMod's README, and `hook_install_api` in WSMod's mod API, which any mod may use.

## How a run works

```
test_launcher.py (with test_launcher.ini)
  ├─ starts the local server, waits for its ports
  ├─ makes a throwaway account
  ├─ makes the client view, laid out as the install is: <output_dir>/<date>_<time>/client/
  │     Patch/ and the install's other entries linked, an Errors/ of its own, and Client64/:
  │     links to the client's files, WSMod's version.dll, and a fresh wsmod/:
  │     mods/agent.dll, settings.ini and diagnostics.ini for this run
  ├─ copies the tests' own Wine prefix into the run's folder
  └─ starts WildStar64.exe from the view, with the account in its environment
        └─ WSMod (its normal build) loads the agent from wsmod/mods
              ├─ takes the account out of the environment
              ├─ guards every connection: only the allowed networks
              └─ runs the stages, logging "agent: stage <name>" in wsmod.log
  ... the game ends, or the launcher ends it at the time limit
  └─ reads the stages and refused connections from wsmod.log, stops the server and the prefix's processes, removes
     the view's links and the prefix copy, writes summary.json, exits 0 (passed), 1 (not passed) or 2 (could not run)
```

### Only local servers

The agent lets the game connect only to the networks it was built with: loopback (`127.0.0.0/8,::1/128`), unless a
git-ignored `networks.local` next to `meson.build` names others. The list is part of the agent's build, not of the
launcher's settings, so whoever writes those cannot widen it.

The guard replaces `connect` and `WSAConnect`, and the `ConnectEx` programs get from `WSAIoctl`. A connection to
any other IPv4 or IPv6 address fails as an unreachable network, and is logged once per address. That covers the login
server, the world server the server hands out, and the banners and other hosts the client contacts by itself.
Container ports published on loopback pass; a live server does not. Name lookups are not covered (they leave the
process through the resolver), and neither are datagrams sent with `sendto` without a connection. It was checked under
Wine; on Windows, WinHTTP's own connections are untested.

WSMod is open source, so this cannot stop someone who builds their own agent. It keeps the agent from being pointed at
a live server by editing a file, and the throwaway accounts exist only on the test server anyway.

### Throwaway accounts

No account is ever written to a file. For each run the launcher makes one with a random email address and password
(`[server] create_account`; Bezgelor's `tools/botkit/scripts/create_test_account.exs` makes one already verified), and
starts the game with it in `WSMOD_TEST_ACCOUNT` and `WSMOD_TEST_PASSWORD`. When it loads, the agent takes both out of
the process's environment block, so nothing the game starts inherits them. It never logs them, and wipes them from
memory once they are no longer needed. Without them the agent ends the game before the game's own code runs (exit
code 70). The realm and character go in `WSMOD_TEST_REALM` and `WSMOD_TEST_CHARACTER`.

Two copies may remain outside the agent's reach, which is why the account must be a throwaway on a throwaway server:
- a C runtime's own copy of the environment inside the game process, made when its DLL loaded, before the agent ran;
- under Wine, the Linux process's environment (`/proc/<pid>/environ`, readable by the same user).

The account command also sees the password as arguments.

Bezgelor has no login without a password, even in its development setup, and its seeds make no account, so a run
always makes its own.

### The client view

The game is never started from the client's own folder. The view, `<run>/client/`, is laid out as the install is,
since the game reads its data from `..\Patch` next to `Client64`. It holds:
- a link to each entry of the install's folder (the one holding `Client64`, with `Patch/` in it);
- an empty `Errors/` of its own, since the game writes its crash reports there;
- `Client64/`, a folder of its own, with:
  - a link to each of the client's files and folders but `version.dll`, `wsmod/` and the `*.log` files (WSMod's, and
    DXVK's `WildStar64_d3d11.log` and the like, which a link would have the run write into the install's);
  - a copy of WSMod's `version.dll` (`[client] wsmod_dll`: the client's own, or one built here);
  - a fresh `wsmod/` with only `agent.dll` in `mods/`, and the run's own settings.

The game runs from there, so the log, settings and screenshots land in the run's folder, the client's own folder is
not written to, and the client's own `wsmod/` (the player's settings and mods) is never read.

The run's `settings.ini` starts with the version of the WSMod it is for, read from that `version.dll`, so WSMod takes
it as its own. It sets:
- `custom_server` pointed at the local server;
- `url_mapper` off, since its rules point at bezgelor.com and the guard would refuse them;
- every performance and graphics feature off (`[wsmod] features_off`), so a run sees the game as it is;
- then any sections `[wsmod] settings` adds.

`[wsmod] diagnostics` gives the run a `diagnostics.ini`, such as one turning on `packet_log` or `event_tracer` for
evidence. `summary.json` lists every feature that ran, which shows when the list of features to turn off falls
behind.

Checked under Wine with a stand-in install: the game's folder is the view's `Client64` (WSMod's files land there), not
the folder the links point to. **Still to check with the real game:**
- whether WildStar writes anywhere else in its install, since those writes would go through a link into the
  install. Every folder the game writes into must become one of the view's own, as `Errors/` is;
- the view on Windows, where links need rights that hard links and junctions do not. The launcher targets Linux for
  now.

### The server in podman

`bezgelor_podman.sh` runs a Bezgelor checkout without installing anything on the machine. It uses a podman pod of two
containers: a fresh PostgreSQL database (`postgres:16-alpine`) and the server (`elixir:1.19.6-otp-28`, the versions
Bezgelor's `docker-compose.yml` and `mise.toml` name).

- **The checkout is copied, not mounted.** The copy is its working tree, uncommitted changes included, without
  `deps/`, `_build/`, `.git/` and `logs/`. So a run tests exactly the files there, and never writes into them.
- **Compiled code and fetched dependencies stay in podman volumes**, so only the first start compiles everything. The
  database goes with the pod. `bezgelor_podman.sh clean` removes the volumes too.
- **Only the game's ports are published, on 127.0.0.1:** login 6600, realm 23115, world 24000. The server hands out
  127.0.0.1 as the world server's address.
- **`start` returns only once the three ports listen inside the pod.** Rootless podman answers on a published port
  before the server behind it listens, so the launcher's own check could not tell.
- **It reads the game data Bezgelor extracts from your client:**
  `python3 -I tools/extract/extract_all.py --client-dir <install>/Patch --out ~/.local/share/bezgelor/data`, run
  from the checkout. That folder is the default; `BEZGELOR_DATA_DIR` names another.

### The Wine prefix

Under Wine a run never uses the prefix you play in. The game keeps its own settings there (options, keybindings, the
last account), so sharing it would let test runs and your play change each other. `[client] wine_prefix` is the
tests' own prefix; it is made with `wineboot` the first time if missing. Each run gets a fresh copy of it in its
folder (`fresh_prefix = yes`, the default), so runs start the same. The launcher refuses `~/.wine` and your
`WINEPREFIX`, and when the run ends it stops everything left in the run's prefix (`wineserver -k`).

## Running a test

1. Build WSMod and the agent: `meson compile -C buildDir` makes `buildDir/version.dll` and
   `buildDir/mods/agent/agent.dll`. For a server
   on another network (a build server's private podman network), first write the networks into
   `mods/agent/networks.local`, one or more per line, `#` starting a comment (`mods/agent/meson.build` shows an
   example). Then run `meson setup --reconfigure buildDir`. The agent's Wine tests expect loopback only, so they fail
   on such a machine.
2. Extract the game data once, if you have not (see [The server in podman](#the-server-in-podman)).
3. Copy `test_launcher.example.ini` to `test_launcher.ini` and fill it in: the client's folder, how to start it, the
   tests' Wine prefix, DXVK, the Bezgelor checkout, where runs go. The example's server commands are
   `bezgelor_podman.sh`'s. It also shows Bezgelor's own scripts, for a machine with Elixir installed. With those,
   `WORLD_PUBLIC_ADDRESS=127.0.0.1` matters: Bezgelor otherwise hands the client the machine's LAN address for the
   world server, which the guard would refuse.
4. `python3 -I mods/agent/test_launcher.py`. It prints each step and how the run went.

A run's folder then holds:
- `summary.json`: the verdict, the stages, the refused connections, the features that ran;
- `server.log`, `account.log` and `game.log`: the commands' output;
- `client/Client64/`, with `wsmod.log`, `version.dll` and `wsmod/`, and `client/Errors/`.

`--keep` leaves the view's links and the prefix copy, to start the same run again by hand.

## What is built

| Stage | State |
|---|---|
| take the account from the environment, refuse without one | done |
| guard every connection: only the allowed networks | done |
| launcher: server, account, client view, run settings, Wine prefix, time limit, verdict | done |
| log in | next: whether the client takes `/account` and `/password` (listed in its argument parser, untested), or the login screen's own functions must be called. If the arguments work, they must be kept out of WSMod's log of the command line |
| pick the realm and the character | to do. A fresh account has no character, so the launcher will make one first (Bezgelor's bot kit can, over the real protocol) |
| enter the world | to do. The signal is the server's `ServerPlayerChanged` (`0x019B`), not a timer |
| screenshots, scene report | to do. The analysis stays outside the game, in Python. Client-side errors (UI and add-on errors, disconnect reasons) are worth reporting next to the picture |

A stage reports with `agent: stage <name>[: detail]`. The run passes when the last stage is `passed`.

## Tests

`meson test -C buildDir --suite agent` runs these three:
- `agent/networks` (host, with ASan and UBSan): reading the network list and addresses, and whether an address is on
  a network.
- `agent_wine` (`tests/run_agent_test.sh`): WSMod's test DLL loads the agent on the stand-in game. Checks:
  - without an account the game ends with 70 before its own code runs;
  - with one, the account is gone from the environment and in no file or output;
  - the guard refuses a connection off the networks (with `connect` and with `ConnectEx`) and lets loopback through.
- `agent_launcher` (`tests/run_launcher_test.sh`): the launcher on a stand-in client and server. Checks:
  - the game runs from the view, with the agent and the run's settings, and not the player's settings or mod;
  - performance and graphics features are off;
  - it runs in a fresh copy of the tests' prefix, never the player's;
  - the client's folder is left exactly as it was, and the links and the prefix copy are removed;
  - the server is stopped;
  - a refused connection is reported;
  - the password is in none of the run's files;
  - the time limit ends a game that runs too long;
  - a file that is not the agent, and the player's prefix, are refused.

`agent_wine` and `agent_launcher` are also in the `wine` suite.
