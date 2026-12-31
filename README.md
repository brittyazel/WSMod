# WSMod

> Unofficial, fan-made project. Not affiliated with or endorsed by NCSOFT, Carbine Studios, or the
> Bezgelor project. See the [Disclaimer](#disclaimer).

WSMod makes the WildStar client (`WildStar64.exe`, build 16042) look better and run faster, and starts it straight into a
community server, [Bezgelor](https://bezgelor.com) unless you set another. It is one file, `version.dll`, that you put
into the game's `Client64/` folder. It works only in memory and never modifies a game file on disk.

## Before and after

The same two views in Woodhaven, a few minutes apart, at 3440x1440. The frame rate is the one the counter in each picture
shows; how much you gain depends on your computer and on the place. Click a picture for its full size.

| Before | With WSMod |
|---|---|
| [![A house in Woodhaven before WSMod, 81.5 FPS][house-before]][house-before] | [![The same house with WSMod, 127.4 FPS][house-after]][house-after] |
| **81.5 FPS** | **127.4 FPS** (+56%) |
| [![The waterfalls at Woodhaven before WSMod, 78.5 FPS][waterfall-before]][waterfall-before] | [![The same waterfalls with WSMod, 130.8 FPS][waterfall-after]][waterfall-after] |
| **78.5 FPS** | **130.8 FPS** (+67%) |

## What it does

Every feature can be switched on or off by itself. Those in the tables are all on by default; each name leads to what it
does in detail and its settings.

### Better graphics

| Feature | What it does |
|---|---|
| [`shadows`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#shadows) | sharper sun shadows that show further away |
| [`ssao`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#ssao) | ambient occlusion: creases, corners, and the ground under things get darker |
| [`cmaa2`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#cmaa2) | smoother edges than the game's FXAA, with less flicker as you move |
| [`terrain_detail`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#terrain_detail) | fine grain on the ground up close, where its textures look blurred |
| [`foliage`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#foliage) | fuller grass and small plants |
| [`lighting`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#lighting) | light with a direction: darker shadows, lamps that light the dark, bright things that keep their color |
| [`distance_render`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#distance_render) | land and sea behind the view distance, where the game has a wall of haze |
| [`lod`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#lod) | trees, rocks, and buildings on that distant land |
| [`godrays`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#godrays) | beams of sunlight under trees and between buildings |
| [`skybox`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#skybox) | a sun, moon, and stars that go around, and shadows with them |

`distance_render` and `lod` need a graphics card with 5 GB of memory or more, and stay off on a smaller one.

### Nicer to use

| Feature | What it does |
|---|---|
| [`map_zoom`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#map_zoom) | zooms the zone map smoothly with the mouse wheel, toward the mouse |
| [`autoloot`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#autoloot) | takes the loot around you by itself (off by default) |

### A higher frame rate

| Feature | What it does |
|---|---|
| [`job_workers`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#job_workers) | fewer worker threads that wait for each other, and a main thread that helps them |
| [`parallel_draws`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#parallel_draws) | records the draws on several threads instead of only the main one |
| [`pose_cull`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#pose_cull) | leaves out the poses and shadows of characters that nothing on screen will show |
| [`occlusion_cull`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#occlusion_cull) | skips what is hidden behind nearer things |
| [`job_signals`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#job_signals) | jobs without a system event each, which are slow under Wine |
| [`texture_jobs`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#texture_jobs) | loads textures without crowding the lock that all of the game's threads share |
| [`script_checks`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#script_checks) | looks less often for scripts that hang |
| [`bone_matrices`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#bone_matrices) | works out the characters' bones without making the processor wait |
| [`sky_reflections`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#sky_reflections) | draws the sky that things reflect ten times a second, not in every frame |

All but `job_workers` are still marked experimental. They do the most on DXVK, which we recommend to
[every Windows player](https://github.com/brittyazel/WSMod/blob/main/docs/DXVK.md).

### Fixes for the game's own mistakes

| Feature | What it does |
|---|---|
| [`asset_names`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#asset_names) | finds the files that the game asks for by a wrong name: textures, spell effects, props |
| [`sky_seams`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#sky_seams) | takes the lines out of the painted skies of Everstar Grove and the Cryo-Plex |
| [`flat_water`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#flat_water) | draws water without waves as flat water, not black |
| [`steady_wind`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#steady_wind) | bends grass in the wind as far at any frame rate |
| [`addon_sizes`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#addon_sizes) | keeps the game from crashing when an addon asks how much memory addons take |
| [`item_icons`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#item_icons) | gives helmets, and some other armor and weapons, the icon that shows what is worn, where the game has one |
| [`wide_map`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#wide_map) | fills screens wider than 2048 pixels with the zone map when it is zoomed all the way in |

### And also

- **Playing on a community server** (on by default): [`custom_server`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#custom_server) and [`args_fixer`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#args_fixer) start the game without a
  launcher or a script. See [Playing on another server](#playing-on-another-server). [`patch_times`](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md#patch_times) lets a copy of
  the game start whose patch files have other dates.
- **Mods**: DLLs in `wsmod/mods/` can hook game functions by address and call back into the game. None ship yet; there
  are [examples](https://github.com/brittyazel/WSMod/tree/main/examples) to start from.
- **[Diagnostics](https://github.com/brittyazel/WSMod/blob/main/docs/features/diagnostics.md)** (off by default), for mapping the game's protocol and rendering:
  [`stack_dump`](https://github.com/brittyazel/WSMod/blob/main/docs/features/diagnostics.md#stack_dump), [`event_tracer`](https://github.com/brittyazel/WSMod/blob/main/docs/features/diagnostics.md#event_tracer), [`sender_tracer`](https://github.com/brittyazel/WSMod/blob/main/docs/features/diagnostics.md#sender_tracer), [`packet_log`](https://github.com/brittyazel/WSMod/blob/main/docs/features/diagnostics.md#packet_log), [`message_injector`](https://github.com/brittyazel/WSMod/blob/main/docs/features/diagnostics.md#message_injector), [`frame_probe`](https://github.com/brittyazel/WSMod/blob/main/docs/features/diagnostics.md#frame_probe), [`light_probe`](https://github.com/brittyazel/WSMod/blob/main/docs/features/diagnostics.md#light_probe), [`time_of_day`](https://github.com/brittyazel/WSMod/blob/main/docs/features/diagnostics.md#time_of_day).

## Install into a client

1. Download a [release](https://github.com/brittyazel/WSMod/releases), or [build it](#development). To check the download,
   see [Verifying a download](https://github.com/brittyazel/WSMod/blob/main/docs/RELEASING.md#verifying-a-download).
2. Copy `version.dll` into the game's `Client64/` folder, next to `WildStar64.exe`.
3. Start `WildStar64.exe` as usual (double-click, Steam, or Bottles). It goes straight to Bezgelor.

**Windows: use DXVK too**, with any graphics card. It runs the game's Direct3D 11 through Vulkan, which WSMod's
performance features are built and tuned for. Copy the 64-bit `d3d11.dll` and `dxgi.dll` of
[dxvk-gplasync](https://gitlab.com/Ph42oN/dxvk-gplasync/-/releases) into `Client64/`; WSMod has the game load them, and
nothing has to be configured. Step by step: [Running WildStar on DXVK under Windows](https://github.com/brittyazel/WSMod/blob/main/docs/DXVK.md).

**Wine / Bottles: set an override.** Wine normally prefers its own `version.dll`. In the program's DLL overrides set
`version` to **Native, then Built-in** (`WINEDLLOVERRIDES="version=n,b"`).

### Uninstall

Delete `Client64/version.dll`, and DXVK's `d3d11.dll` and `dxgi.dll` if you added them. The game is back to stock; nothing
else was modified. You may also delete `Client64/wsmod/`, `Client64/wsmod.log`, and `Client64/wsmod.old.log`.

## Settings (`wsmod/settings.ini`)

The first start creates `Client64/wsmod/settings.ini`, with a section for each feature and a comment above each setting.
To turn a feature off, set `enabled = no` in its section and start the game again:

```
[foliage]
enabled = no
```

An update of WSMod keeps what you changed. To get a fresh file, delete it. All settings, and how to switch features off
while the game runs, to compare: [docs/settings.md](https://github.com/brittyazel/WSMod/blob/main/docs/settings.md).

## Playing on another server

Change `auth` in `settings.ini`; what is left empty follows from it:

```
[custom_server]
auth = bezgelor.com
```

**The game sends its crash reports to that server.** A report is not encrypted and holds your Windows user name, your
computer's name, and a dump of the game's memory. `crash_reports = none` sends none.

The other settings, and what happens to arguments you give the game yourself: [docs/features/custom-server.md](https://github.com/brittyazel/WSMod/blob/main/docs/features/custom-server.md).

## Troubleshooting

- **Look at `Client64/wsmod.log` first.** Every line is timestamped; it says what the loader did and why
  it refused anything. Once it is over 5 MB, the next start keeps it as `wsmod.old.log` and begins a new one.
- **No `wsmod.log` appears:** the DLL did not load. Check it is in `Client64/` beside the exe, is named
  `version.dll` in lower case, and (Wine) that the `version` override above is set.
- **A window says that `settings.ini` has a mistake:** it names the line. Put that right, or delete the file to get a
  fresh one, and start the game again.
- **The old launcher opens instead of the game:** the game got no `/auth`. Check that `custom_server` and `args_fixer`
  are both `enabled = yes` in `settings.ini`.
- **"Patch failed. Failed to connect to patch server. (a02f0067)":** this is the old launcher, `WildStar.exe`. Start
  `Client64/WildStar64.exe` instead. If that is what you started, look in `wsmod.log` for a line of `patch_times`. If it
  says that the patch files may have any date, an `.index` file in `Patch/` is damaged or of another version: copy the
  `Patch` folder again.
- **The game does not start, or stutters, on DXVK:** see the troubleshooting in [docs/DXVK.md](https://github.com/brittyazel/WSMod/blob/main/docs/DXVK.md#troubleshooting).
  Deleting `d3d11.dll` and `dxgi.dll` from `Client64/` (or `Client64/wsmod/mods/`) puts the game back on Windows' own Direct3D.
- **Antivirus flags `version.dll`:** proxy-DLL loaders look like injectors to heuristic scanners (see [docs/RELEASING.md](https://github.com/brittyazel/WSMod/blob/main/docs/RELEASING.md)), so a
  false positive is possible. Build it yourself from source if in doubt, or compare against the checksum
  published with a release.

## Status

Played with on Windows 11 (on Windows' own Direct3D 11 and on DXVK) and under Wine/Bottles with DXVK, mostly on AMD
graphics cards. A player has run the performance features on an NVIDIA card's own Direct3D 11 on Windows; not yet on
an Intel card. `lighting`, `distance_render`, `lod`, `godrays`, and `skybox`, on by default since 0.4.0, have been seen
on AMD cards only. Mod hooks have been tested only against a stand-in program, not in the game.

[Bug reports and ideas](https://github.com/brittyazel/WSMod/issues/new/choose) are welcome. A bug report needs the latest
release, your `settings.ini`, and your `wsmod.log`, but not one made with `packet_log` or `event_tracer` on, which can
hold your chat and more.

## Development

`WildStar64.exe` imports `VERSION.dll`, so a `version.dll` in its folder is loaded first. Ours forwards every export to
the real system DLL and hooks the game's entry point, where it starts the features and loads the mods.

Building needs [Meson](https://mesonbuild.com), Ninja, `x86_64-w64-mingw32-gcc` (MinGW-w64), and a native `gcc`; the
integration test needs Wine.

```
meson setup buildDir --cross-file cross/mingw64.txt
meson compile -C buildDir                  # buildDir/version.dll and the example mods
meson test -C buildDir --suite host        # unit tests
meson test -C buildDir --suite wine        # integration test, against a stand-in program under Wine
```

- [CONTRIBUTING.md](https://github.com/brittyazel/WSMod/blob/main/CONTRIBUTING.md): the code standards, and more on
  building and testing.
- [docs/ARCHITECTURE.md](https://github.com/brittyazel/WSMod/blob/main/docs/ARCHITECTURE.md): the startup order, where everything is, and how to add a feature.
- [docs/](https://github.com/brittyazel/WSMod/tree/main/docs): how the larger features work, with measurements, and
  [what was tried and dropped](https://github.com/brittyazel/WSMod/blob/main/docs/research/tried-and-dropped.md).

## Acknowledgements

- **[Bezgelor](https://bezgelor.com)** ([source code](https://github.com/jrimmer/bezgelor)), the
  community-run WildStar server project, which makes this loader worth having. The default server in `settings.ini` and the client arguments it generates
  (`/auth`, `/authNc`, `/patcher`, `/SettingsKey`, `/realmDataCenterId`) come from its
  [Linux client guide](https://bezgelor.com/community/docs/linux-client), which also explains why the
  client needs those arguments to start. Thank you to the Bezgelor team.
- **[MinHook](https://github.com/TsudaKageyu/minhook)** by Tsuda Kageyu, the x64 detour engine the hooks
  are built on (BSD-2-Clause, bundled in `libs`; its notice is reproduced in
  [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt)).
- **[ASSAO](https://github.com/GameTechDev/ASSAO)** by Filip Strugar and Intel, the ambient occlusion `ssao` works
  with, adapted in `src/graphics/ssao/assao.hlsl` (MIT, in
  [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt)).
- **[CMAA2](https://github.com/GameTechDev/CMAA2)** by Filip Strugar and Intel, the antialiasing of `cmaa2` (Apache 2.0,
  bundled in `libs`; its license is in [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt)).

## License

The loader is released under the [MIT License](LICENSE); every source file carries an
`SPDX-License-Identifier: MIT` header. `libs` is MinHook, which keeps its own BSD-2-Clause
license, and Intel's CMAA2, which keeps its Apache 2.0 license (see their `LICENSE.txt`). This project contains no game code or game files.
If you share `version.dll`, keep `THIRD_PARTY_NOTICES.txt` with it.

## Disclaimer

This is an unofficial, fan-made project for the community. It is **not affiliated with, authorized,
sponsored, or endorsed by** NCSOFT, Carbine Studios, or the Bezgelor project. *WildStar* and related names
and marks are trademarks of their respective owners and are used here only to say which game this software
works with. Bezgelor is an independent community project; the default server in `settings.ini` is a
convenience, not an endorsement in either direction.

- **No game content.** This repository contains no game code, game data, or game files. You need your own
  legitimately obtained copy of the client. The loader works only in memory and never modifies the files
  on disk.
- **Use at your own risk.** The software is provided "as is", without warranty of any kind (see
  [LICENSE](LICENSE)). Modifying a running program can cause crashes, data loss, or other problems.
- **Mods are native code.** A mod DLL can do anything the game process can do. Only install mods from
  sources you trust.
- **Follow the rules.** Connecting to a server means following that server's rules and terms. You are
  responsible for how you use this software and for complying with the laws and agreements that apply to you.

[house-before]: https://raw.githubusercontent.com/brittyazel/WSMod/main/assets/images/screenshots/woodhaven-house-before.jpg
[house-after]: https://raw.githubusercontent.com/brittyazel/WSMod/main/assets/images/screenshots/woodhaven-house-after.jpg
[waterfall-before]: https://raw.githubusercontent.com/brittyazel/WSMod/main/assets/images/screenshots/woodhaven-waterfall-before.jpg
[waterfall-after]: https://raw.githubusercontent.com/brittyazel/WSMod/main/assets/images/screenshots/woodhaven-waterfall-after.jpg
