# WSMod

> Unofficial, fan-made project. Not affiliated with or endorsed by NCSOFT, Carbine Studios or the
> Bezgelor project. See the [Disclaimer](#disclaimer).
>
> **Tested so far only in a Wine/Bottles install of the client**, plus a stand-in test program. It has
> not been tried on native Windows. See [Status](#status).

WSMod is a client-side mod loader for the WildStar client (`WildStar64.exe`, build 16042). It adds three things
without modifying any game file on disk:

1. **A built-in custom server setting** (`wsmod/server.ini`, Bezgelor by default), so the game starts
   without a launcher script. See [WildStar Custom Server](#wildstar-custom-server-the-loaders-base-feature).
2. **Byte patches** from a text manifest (`wsmod/patches.ini`), applied only if the bytes in memory
   are exactly what the manifest expects.
3. **Mod DLLs** (`wsmod/mods/*.dll`) that can hook game functions by address and call back into the game.

Nothing is installed beyond one DLL: `version.dll` placed in `Client64/`.

## How it gets into the game

`WildStar64.exe` imports `VERSION.dll`, so a `version.dll` in its folder is loaded first. Ours forwards
every export to the real system DLL, then hooks the game's entry point. When the game starts, the hook
applies the patch manifest, loads the mods, and continues into the real entry point. See
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## WildStar Custom Server (the loader's base feature)

`WildStar64.exe` expects its first command-line word to be `/auth` (the retail launcher starts it with no
program name). Started the normal Windows way, it opens the old launcher instead. The loader fixes this
itself: it hands the game the right arguments, so any way of starting `WildStar64.exe` works, and **the
default server is [Bezgelor](https://bezgelor.com)**.

The first time the game starts, the loader creates `Client64\wsmod\server.ini`:

```
server               = bezgelor.com
language             = en     # default en
realm_data_center_id = 9      # default 9

# enabled = no                (shown commented out; uncomment to stop supplying arguments)
```

Edit it to use another server (host name or IP, optional port). The generated arguments are the ones the
[Bezgelor Linux docs](https://bezgelor.com/community/docs/linux-client) give: `/auth S /authNc S /lang L /patcher S /SettingsKey WildStar /realmDataCenterId N`.

| Setting | Meaning |
|---|---|
| `server` | host or IP, optional `:port` (letters, digits, `. - : _` only) |
| `language`, `realm_data_center_id` | optional, defaults `en` and `9` |
| `enabled = no` | do not supply arguments from this file (normal command-line arguments still work) |
| `args = ...` | replace the generated arguments completely |

### Two independent parts

1. **Normal command-line arguments always work.** `WildStar64.exe /auth host /authNc host ...` has its
   program name dropped, so the game accepts it. No `server.ini` is involved, and this works even with
   `enabled = no`.
2. **`server.ini` supplies the arguments when none were given.**

| Started with | The game sees |
|---|---|
| nothing (just the program) | the arguments built from `server.ini` (Bezgelor by default) |
| `/auth host /authNc host ...` | exactly those arguments; `server.ini` is ignored |
| `/lang fr` (no `/auth`) | the `server.ini` arguments, then `/lang fr` |
| `/auth ...` with no program name (an old starter script) | unchanged, no hook installed |

Other rules: an existing file is never overwritten; unset keys keep the defaults; only the game's own
calls see the rewritten line. A `server.ini` that exists but has a mistake in it is refused (logged in
`wsmod.log`) and nothing is supplied, so a typo never connects you to the wrong server.

## Layout

| Path | What |
|---|---|
| `src/proxy/` | the `VERSION.dll` stand-in (forwarding only, no logic) |
| `src/utils/` | small generic helpers with no dependencies: byte patterns, string helpers (host-tested) |
| `src/platform/` | the raw base: every call into Windows and the game process (game image/RVA helpers, memory writes, hooks, files, DLL loading, command line, log) |
| `src/features/` | what the loader does, built on the platform API: startup order, patch engine, manifest and server-config parsers, command-line rewrite, mod loader |
| `include/wsmod_api.h` | the interface mods are written against |
| `examples/` | example mods; `example_trace_c/` (C) and `example_trace_cpp/` (C++) are templates |
| `libs/minhook/` | MinHook (BSD-2), the detour engine; see its `SOURCE.md` |
| `tests/` | host unit tests and the Wine integration test |

## Build and test

Needs [Meson](https://mesonbuild.com) and Ninja, `x86_64-w64-mingw32-gcc` (MinGW-w64), a native `gcc`, and (for the integration test) Wine.

```
meson setup buildDir --cross-file cross/mingw64.txt
meson compile -C buildDir                  # buildDir/version.dll, buildDir/example_trace_c.dll
meson test -C buildDir --suite host        # unit tests of the host-testable feature modules, with ASan/UBSan
meson test -C buildDir --suite wine        # proxy + entry hook + patch + hook, against a stand-in program under Wine
```

`buildDir/version.dll` is the file you install. The Wine test uses a throwaway Wine prefix
(`WSMOD_WINEPREFIX`, default `~/.cache/wsmod-wine-prefix`) and a small stand-in program, **not the game**.
The example mod hooks the function whose RVA is in the environment variable `WSMOD_TRACE_RVA`.

## Install into a client

1. Build it (see above) or download a [release](../../releases) and check it against `SHA256SUMS` (see [docs/RELEASING.md](docs/RELEASING.md)). Keep `THIRD_PARTY_NOTICES.txt` with it if you share it.
2. Copy `version.dll` into the game's `Client64/` folder, next to `WildStar64.exe`.
3. Start `WildStar64.exe` as usual (double-click, Steam, or Bottles). The first start creates
   `Client64/wsmod/server.ini` with the Bezgelor defaults and the game goes straight to that server.
4. Optional: edit `server.ini` (see above), add `Client64/wsmod/patches.ini`, or drop mods into `Client64/wsmod/mods/`.

**Wine / Bottles:** the loader is a native-named `version.dll`, and Wine normally prefers its own built-in
copy. In the program's DLL overrides set `version` to **Native, then Built-in** (`WINEDLLOVERRIDES="version=n,b"`).

### Uninstall
Delete `Client64/version.dll`. The game is back to stock; nothing else was modified. You may also delete
`Client64/wsmod/` and `Client64/wsmod.log`.

### Troubleshooting
- **Look at `Client64/wsmod.log` first.** Every line is timestamped; it says what the loader did and why
  it refused anything.
- **No `wsmod.log` appears:** the DLL did not load. Check it is in `Client64/` beside the exe, is named
  `version.dll` in lower case, and (Wine) that the `version` override above is set.
- **The old launcher opens instead of the game:** the loader did not supply arguments. The log says why
  (`server.ini` rejected or `enabled = no`).
- **A patch shows `SKIPPED: bytes do not match`:** the manifest is for a different client build; this is the safety
  check working, not an error to bypass.
- **Antivirus flags `version.dll`:** proxy-DLL loaders look like injectors to heuristic scanners (see [docs/RELEASING.md](docs/RELEASING.md)), so a
  false positive is possible. Build it yourself from source if in doubt, or compare against the checksum
  published with a release.

## Addresses

Everything is an RVA (offset from the image base), so a relocated image does not matter. A decompiler
address minus `0x140000000` is the RVA; the manifest also accepts `va =` directly.

## Status

Verified in the real game (Bottles): the proxy loads, the entry hook fires, and the
default `server.ini` starts the client straight into Bezgelor with no launcher script.

Verified only against the stand-in program under Wine: byte patches, refusal of mismatching patches,
and mod hooks. No game patches or mods ship yet.

## Acknowledgements

- **[Bezgelor](https://bezgelor.com)** ([source code](https://github.com/jrimmer/bezgelor)), the
  community-run WildStar server project, which makes this loader worth having. The default server in `server.ini` and the client arguments it generates
  (`/auth`, `/authNc`, `/patcher`, `/SettingsKey`, `/realmDataCenterId`) come from its
  [Linux client guide](https://bezgelor.com/community/docs/linux-client), which also explains why the
  client needs those arguments to start. Thank you to the Bezgelor team.
- **[MinHook](https://github.com/TsudaKageyu/minhook)** by Tsuda Kageyu, the x64 detour engine the hooks
  are built on (BSD-2-Clause, bundled in `libs`; its notice is reproduced in
  [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt)).

## License

The loader is released under the [MIT License](LICENSE); every source file carries an
`SPDX-License-Identifier: MIT` header. `libs` is MinHook, which keeps its own BSD-2-Clause
license (see its `LICENSE.txt`). This project contains no game code or game files.

## Disclaimer

This is an unofficial, fan-made project for the community. It is **not affiliated with, authorized,
sponsored or endorsed by** NCSOFT, Carbine Studios, or the Bezgelor project. *WildStar* and related names
and marks are trademarks of their respective owners and are used here only to say which game this software
works with. Bezgelor is an independent community project; the default server in `server.ini` is a
convenience, not an endorsement in either direction.

- **No game content.** This repository contains no game code, game data or game files. You need your own
  legitimately obtained copy of the client. The loader works only in memory and never modifies the files
  on disk.
- **Use at your own risk.** The software is provided "as is", without warranty of any kind (see
  [LICENSE](LICENSE)). Modifying a running program can cause crashes, data loss or other problems.
- **Mods are native code.** A mod DLL can do anything the game process can do. Only install mods from
  sources you trust.
- **Follow the rules.** Connecting to a server means following that server's rules and terms. You are
  responsible for how you use this software and for complying with the laws and agreements that apply to you.
