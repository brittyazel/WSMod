# WildStar-Mod-Loader

A client-side mod loader for the WildStar client (`WildStar64.exe`, build 16042). It adds two things
without modifying any game file on disk:

1. **Byte patches** from a text manifest (`wsmod/patches.ini`), applied only if the bytes in memory
   are exactly what the manifest expects.
2. **Mod DLLs** (`wsmod/mods/*.dll`) that can hook game functions by address and call back into the game.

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
default server is Bezgelor**.

The first time the game starts, the loader creates `Client64\wsmod\server.ini`:

```
server               = bezgelor.com
language             = en     # default en
realm_data_center_id = 9      # default 9
```

Edit it to use another server (host name or IP, optional port). The generated arguments are the ones the
Bezgelor Linux docs give: `/auth S /authNc S /lang L /patcher S /SettingsKey WildStar /realmDataCenterId N`.

| Setting | Meaning |
|---|---|
| `server` | host or IP, optional `:port` (letters, digits, `. - : _` only) |
| `language`, `realm_data_center_id` | optional, defaults `en` and `9` |
| `enabled = no` | start the client with its original command line (no server is set) |
| `args = ...` | replace the generated arguments completely |

Rules: an existing file is never overwritten; unset keys keep the defaults; a command line that already
starts with `/auth` (an existing starter script) is left alone; extra arguments after the program name are
kept; only the game's own calls see the rewritten line. A file that exists but has a mistake in it is refused
(logged in `wsmod.log`) and the command line is left untouched, so a typo never connects you to the wrong
server. See `examples/server.ini`.

## Layout

| Path | What |
|---|---|
| `src/proxy/` | the `VERSION.dll` stand-in (forwarding only, no logic) |
| `src/core/` | the loader: log, image/RVA helpers, memory writes, patch engine, manifest parser, hook wrapper, mod loader |
| `examples/` | sample config files |
| `include/wsmod_api.h` | the interface mods are written against |
| `mods/` | mods; `example_trace/` is a template |
| `third_party/minhook/` | MinHook (BSD-2), the detour engine; see its `SOURCE.md` |
| `tests/` | host unit tests and the Wine integration test |

## Build and test

Needs `x86_64-w64-mingw32-gcc` (MinGW-w64), `gcc`, and (for the integration test) Wine.

```
make               # out/version.dll
make test-host     # unit tests of the pure modules (hexbytes, manifest), with ASan/UBSan
make test-wine     # proxy + entry hook + patch + hook, against a stand-in program under Wine
make mod-example TRACE_RVA=0x34a3a0
```

`make test-wine` uses a throwaway Wine prefix (`WSMOD_WINEPREFIX`, default `~/.cache/wsmod-wine-prefix`).
It tests against a small stand-in program, **not the game**.

## Install into a client

Copy `out/version.dll` to `Client64/`. Optionally create `Client64/wsmod/patches.ini` and
`Client64/wsmod/mods/`. Remove `version.dll` to return to the stock game. Everything the loader does is
written to `Client64/wsmod.log`.

## Addresses

Everything is an RVA (offset from the image base), so a relocated image does not matter. A decompiler
address minus `0x140000000` is the RVA; the manifest also accepts `va =` directly.

## Status

Verified in the real game (Bottles): the proxy loads, the entry hook fires, and the
default `server.ini` starts the client straight into Bezgelor with no launcher script.

Verified only against the stand-in program under Wine: byte patches, refusal of mismatching patches,
and mod hooks. No game patches or mods ship yet.
