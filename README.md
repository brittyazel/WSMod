# WSMod

> Unofficial, fan-made project. Not affiliated with or endorsed by NCSOFT, Carbine Studios or the
> Bezgelor project. See the [Disclaimer](#disclaimer).
>
> **Tested so far only in a Wine/Bottles install of the client**, plus a stand-in test program. It has
> not been tried on native Windows. See [Status](#status).

WSMod is a client-side mod loader for the WildStar client (`WildStar64.exe`, build 16042). It adds three things
without modifying any game file on disk:

1. **A built-in custom server setting** (the `[custom_server]` section of `wsmod/settings.ini`, Bezgelor by default), so the game starts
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

The first time the game starts, the loader creates `Client64\wsmod\settings.ini`, the one file that holds the
settings of every feature, one `[section]` each. The Custom Server section looks like this:

```
[custom_server]
auth = bezgelor.com
auth_nc = bezgelor.com
patcher = bezgelor.com
language = en
settings_key = WildStar
realm_data_center_id = 9

# supply_arguments = no   (shown commented out; uncomment to stop supplying arguments)
```

Each key sets one argument, so the login, NCSoft login and patcher servers can all be different. Edit them to use
another server (host name or IP, optional port). The generated arguments are the ones the
[Bezgelor Linux docs](https://bezgelor.com/community/docs/linux-client) give: `/auth A /authNc N /lang L /patcher P /SettingsKey K /realmDataCenterId I`.

| Setting | Meaning |
|---|---|
| `auth` | `/auth`: the login server, host or IP with an optional `:port` (letters, digits, `. - : _` only). Default `bezgelor.com` |
| `auth_nc` | `/authNc`: the NCSoft login server, same form. Needed to log in. Default `bezgelor.com` |
| `patcher` | `/patcher`: the patcher host, same form. Default `bezgelor.com` |
| `language` | `/lang`: 2 to 8 letters. Default `en` |
| `settings_key` | `/SettingsKey`: letters, digits and `_`. Default `WildStar` |
| `realm_data_center_id` | `/realmDataCenterId`: a number, 0 to 9999. Default `9` |
| `supply_arguments = no` | do not supply arguments from this file (normal command-line arguments still work) |
| `args = ...` | replace the generated arguments completely |

### Two independent parts

1. **The `args_fixer` feature removes the program name.** `WildStar64.exe /auth host /authNc host ...` has its
   program name dropped, so the game accepts it. No `settings.ini` setting is involved, and this works even with
   `supply_arguments = no`. Keep it on: the game does not start without it.
2. **The `custom_server` feature supplies the arguments when none were given.** It needs `args_fixer`, which runs
   first. A game started with `/auth` has exactly the arguments it was given.

| Started with | The game sees |
|---|---|
| nothing (just the program) | the arguments built from `settings.ini` (Bezgelor by default) |
| `/auth host /authNc host ...` | exactly those arguments; `settings.ini` is ignored |
| `/lang fr` (no `/auth`) | the `settings.ini` arguments, then `/lang fr` |
| `/auth ...` with no program name (an old starter script) | unchanged, no hook installed |

Other rules: an existing file is never overwritten; unset keys keep the defaults; only the game's own
calls see the rewritten line. A `settings.ini` that exists but has a mistake in it, whether a bad value or a
syntax error anywhere in the file, is refused (logged in `wsmod.log`) and nothing is supplied, so a typo never
connects you to the wrong server.

## Settings (`wsmod/settings.ini`)

One file configures every feature. Each feature has a `[section]` named after it, and every feature accepts
`enabled = yes` or `enabled = no` to switch it on or off:

```
[custom_server]
auth = bezgelor.com

[winhttp_timeout]
enabled = no        # every section starts with this line, yes or no

[stack_dump]
enabled = no

[event_tracer]
enabled = no

[sender_tracer]
enabled = no

[packet_probe]
enabled = no

[packet_log]
enabled = no

[message_injector]
enabled = no

[frame_probe]
enabled = no

[ssao]
enabled = no

[shadows]
enabled = no
```

| Feature | On by default? | What it does |
|---|---|---|
| `args_fixer` | yes | removes the program name from the front of the command line, which the game needs to start. It has no settings |
| `custom_server` | yes | supplies the client arguments for the configured server (see above) |
| `winhttp_timeout` | **no** | puts a time limit (`timeout_ms`, default 10000) on the game's web requests. The game waits for its asset downloads forever, so one the server never answers can freeze the game, for example when quitting. `log_requests = yes` logs each request's verb and path |
| `url_mapper` | yes | replaces web addresses in the game's `RealmDataCenter` table row (the banner host, the auth host and others) and in the game's own image (the crash report address, the default patcher host). Up to eight rules, `replace` to `replace_8`, each `old text -> new text`; the new text cannot be longer than the old |
| `stack_dump` | **no** | a diagnostic: while the game is hung, create an empty file `wsmod\dump_stacks` in the game folder and every thread's call stack is written to `wsmod.log` |
| `event_tracer` | **no** | a diagnostic for mapping the protocol: every Lua event the game fires is written to `wsmod.log` with its arguments and the number of the server message being handled when it fired. `log_messages = yes` also logs every server message; `messages_only = yes` leaves out events that come from the interface or timers |
| `sender_tracer` | **no** | a diagnostic for mapping the protocol: every message the game sends to the server is written to `wsmod.log` with its number and the address in the game's code it was sent from. `stack = yes` adds the whole call stack |
| `packet_probe` | **no** | a diagnostic for mapping the protocol: hooks the function that takes each decoded message from the server, and writes the raw bytes of the objects it is handed for the first `dump_first` messages (default 12) to `wsmod.log`. `log_ids = yes` logs every message number |
| `packet_log` | **no** | a diagnostic for mapping the protocol: hooks the game's packet decrypt and encrypt functions and writes each packet's number, length and first `dump_bytes` bytes, in the clear, to `wsmod.log` (`incoming`, `outgoing`, `limit` choose what and how many; `full` lists numbers to show up to 65536 bytes of, `skip` lists numbers to leave out). The client's bundle packet 0x038c is shown as the message inside it (`unwrap`). Each connection's key is written once (`log_keys`) |
| `message_injector` | **no** | a diagnostic for testing the game's handling of one message: with `id` set, keeps a copy of the first message with that number and writes its bytes to `wsmod.log`; with `deliver = yes` it hands the game that copy again after `delay_seconds`, `count` times, optionally with `patch` edits (`0x10=2a000000`). A copy that points at other data can crash the game, the log says which words look like pointers |
| `frame_probe` | **no** | a diagnostic for mapping the game's rendering: while in the game, create an empty file `wsmod\capture_frame` in the game folder and the next `frames` frames (default 1, up to 8) are written to `wsmod.log`, one line per pass: its shaders, render targets, textures read, viewport, blending and depth. `python3 tools/frame_map.py wsmod.log` names the shaders, using the game's extracted `.sho` files |
| `ssao` | **yes** | ambient occlusion, which the game does not have: creases, corners and the ground under things get darker. It goes into the game's own ambient-occlusion slot, so only the sky's light is darkened, not the sun's, and fog, water, particles and the interface are not touched. `strength` (percent, default 250) and `radius_cm` (default 250) set how dark and how wide; `enable_detail_pass` (default yes) adds a second, short look at full size that catches small detail such as grass and creases, which the wide one steps over, and `detail_strength` (default 250) and `detail_radius_cm` (default 40) set its darkness and reach; `half_resolution` (default no) works it out at half size when yes (about a quarter of the GPU cost, a little softer); for checking it, and not for play: `debug_show_ao = yes` shows only the occlusion (the scene goes grey), `debug_log_cost = yes` logs its GPU time, `debug_ao_trace = yes` logs the kinds of lighting round it sees and why one went without the occlusion, to find bugs. Cannot be on together with `frame_probe` |
| `shadows` | **yes** | sharper sun shadows. The game spreads its one shadow map over about 218 m of ground while its shadows fade out by 45 m, so they come out soft; `refit` (default yes) fits the map to the ground the shadows reach. `map_size` (default 8192) makes the game's shadow map that many texels across instead of its 4096, so shadows are sharper at every distance (at the game's full reach about 1.6 cm of ground a texel instead of 3.1; a viewport can span at most 16384 texels, so nothing gets finer than about 1.3 cm), for 128 MB of video memory (16384: 512 MB; 0: the game's size). `shadow_distance_m` (default 100: as far as the game's shadow map's area allows, about 50-70 m; 0: as far as the game draws them, about 45 m) sets how far from the camera shadows are drawn: shorter is sharper only up to a point (with the 8192 map, 37 m or less is as sharp as it gets, 1.3 cm of ground a texel against 1.6 cm at 45 m; with the game's 4096 map, 17 m, against 3.1 cm) and shadows end sooner; further than the game's (up to 100) goes as far as the game's shadow map's area allows, 90% of the way to its nearest edge (about 55-60 m; the game draws no shadow casters beyond it), and stays sharp only with a large `map_size`. When a shorter reach is set and the camera is zoomed far out from the character, the reach grows to about 1.4 times the camera's distance, so the character keeps its shadow (in 2 m steps: it grows at once, and shrinks once it is a step more than needed). The map's depth bias is made as much smaller as its texels, so shadows meet what casts them more closely. `filter` (default yes) replaces the game's 3x3 shadow filter with a smoother one: edges come out smooth instead of stepped, sharp where a shadow meets what casts it and softer further away, as the sun's own are; `filter_radius_cm` (default 1) sets how soft every edge is (never less than 1.5 of the shadow map's texels, which grow when the camera zooms out), `penumbra_mm_per_m` (default 5, about the sun's own) how much softer a shadow gets for each metre from what casts it (0: the same everywhere); `shadow_ambient_percent` (default 30) how much of the sky's light a shadow takes away as well as the sun's, so shadows still show where the sun is weak (it goes through the game's ambient-occlusion slot, which only the shaders ssao draws with apply everywhere: fully only with ssao on). `shadow_ambient_height_m` (default 3; 0: every shadow) lets only shadows cast from at most that many metres off the surface they fall on take sky light, fading out over the next 2 m: characters' shadows do, tree canopies' and roofs' do not, so shaded areas are not dimmed. With it, `shadow_ambient_characters` (default yes) keeps characters' shadows taking sky light inside the shadow of something taller too (the game's shadow map holds only what is nearest the sun, so under a canopy it has no character in it): characters are drawn a second time into a 4096x4096 shadow map of their own (32 MB). `hide_blob_shadow` (default yes) leaves out the game's blob shadow, the soft dark disc it also draws under each character, which shows as a smudge around the feet next to the sharp shadow. For checking it: `debug_log_shadow = yes` logs the refit's zoom, any draw that has the shadow map bound without being one of the shaders the refit corrects, and the shadow constants every 10 seconds (the area the map spans, its filter, how far shadows reach, how often the filter worked its shadow out) and, every minute, the constants and depth bias of the draws that render the map. With it on, creating an empty file `wsmod\dump_shadow_draws` in the game folder logs every draw of the next shadow pass (what it binds, and where it is), then deletes the file. `debug_log_cost = yes` logs every 10 seconds the GPU time per frame of the game's shadow pass, our filter, the G-buffer copy and the whole frame, and the CPU time each feature's D3D11 hooks take; with `shadow_ambient_characters` it also leaves the character map out every other 10 seconds and says so, with how many characters' draws it took a frame and their CPU time, so the frame can be compared with it and without it (characters' shadows under trees come and go meanwhile). Can be on together with `ssao`, not with `frame_probe` |

- The file is created on the first start with every feature's defaults, and is never overwritten. A feature that is
  missing from it, for example one added by a later version, keeps its default, on or off. Delete the file to get a fresh one.
- Lines starting with `#` are comments. Yes/no values accept `yes`, `no`, `true`, `false`, `1` and `0`.
- A mistake in a key name or section name is warned about in `wsmod.log` and ignored. A syntax error rejects the whole
  file: features then run with their defaults, except the custom server, which does nothing.

## Layout

| Path | What |
|---|---|
| `src/proxy/` | the `VERSION.dll` stand-in (forwarding only, no logic) |
| `src/utils/` | small generic helpers with no dependencies: byte patterns, string helpers (host-tested) |
| `src/platform/` | the raw base: every call into Windows and the game process (game image/RVA helpers, memory writes, hooks, files, DLL loading, process facts, stack traces, log) |
| `src/startup.c` | the startup order (features, then patches, then mods) and the entry-point hook |
| `src/core/` | the machinery: patch engine, manifest parser, mod loader, the command-line step chain. It never names a feature |
| `src/features/` | one folder per feature, meaning a fix or an enhancement (`args_fixer`, `custom_server`, `winhttp_timeout`, `url_mapper`, `stack_dump`, `event_tracer`, `sender_tracer`, `packet_probe`, `message_injector`, `frame_probe`, `ssao`), built on core and platform; `registry.c` lists them |
| `include/wsmod_api.h` | the interface mods are written against |
| `examples/` | example mods; `example_trace_c/` (C) and `example_trace_cpp/` (C++) are templates |
| `libs/minhook/` | MinHook (BSD-2), the detour engine; see its `SOURCE.md` |
| `tests/` | host unit tests and the Wine integration test |

## Build and test

Needs [Meson](https://mesonbuild.com) and Ninja, `x86_64-w64-mingw32-gcc` (MinGW-w64), a native `gcc`, and (for the integration test) Wine.

```
meson setup buildDir --cross-file cross/mingw64.txt
meson compile -C buildDir                  # buildDir/version.dll, buildDir/example_trace_c.dll
meson test -C buildDir --suite host        # unit tests of the host-testable core and feature modules, with ASan/UBSan
meson test -C buildDir --suite wine        # proxy + entry hook + patch + hook, against a stand-in program under Wine
```

`buildDir/version.dll` is the file you install. The Wine test uses a throwaway Wine prefix
(`WSMOD_WINEPREFIX`, default `~/.cache/wsmod-wine-prefix`) and a small stand-in program, **not the game**.
The example mod hooks the function whose RVA is in the environment variable `WSMOD_TRACE_RVA`.

## Install into a client

1. Build it (see above) or download a [release](../../releases) and check it against `SHA256SUMS` (see [docs/RELEASING.md](docs/RELEASING.md)). Keep `THIRD_PARTY_NOTICES.txt` with it if you share it.
2. Copy `version.dll` into the game's `Client64/` folder, next to `WildStar64.exe`.
3. Start `WildStar64.exe` as usual (double-click, Steam, or Bottles). The first start creates
   `Client64/wsmod/settings.ini` with the Bezgelor defaults and the game goes straight to that server.
4. Optional: edit `settings.ini` (see above), add `Client64/wsmod/patches.ini`, or drop mods into `Client64/wsmod/mods/`.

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
  (`settings.ini` rejected, or `supply_arguments = no`, or the feature switched off with `enabled = no`).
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
default `settings.ini` starts the client straight into Bezgelor with no launcher script.

Verified only against the stand-in program under Wine: byte patches, refusal of mismatching patches,
and mod hooks. No game patches or mods ship yet.

## Acknowledgements

- **[Bezgelor](https://bezgelor.com)** ([source code](https://github.com/jrimmer/bezgelor)), the
  community-run WildStar server project, which makes this loader worth having. The default server in `settings.ini` and the client arguments it generates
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
works with. Bezgelor is an independent community project; the default server in `settings.ini` is a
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
