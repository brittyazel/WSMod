# Running WildStar on DXVK under Windows

[DXVK](https://github.com/doitsujin/dxvk) translates the game's Direct3D 11 into Vulkan as it runs. **Every Windows
player should use it**, whatever the graphics card: WSMod's performance features are built and measured on DXVK, and
they make the biggest difference there. WSMod has the game load DXVK from its own folder whenever DXVK's two DLLs are
there: there is nothing to switch on.

Setting it up is plug-and-play and fully reversible: you copy two `.dll` files into the game's folder, and delete them
to go back.

## Why

- **The main thread.** WildStar sends every draw to the graphics driver from its main thread, and in busy places
  that thread is what limits the frame rate. WSMod's `parallel_draws` records those draws on several threads into
  Direct3D 11 command lists, which the main thread then only has to hand over. How cheap that hand-over is depends on
  the driver: DXVK records command lists itself and does its Vulkan work on a thread of its own, so the main thread
  is left with almost nothing. A driver that does not record them makes the main thread send every recorded draw to
  the driver again. Measured, for the same shadow pass of about 1,500 draws: about 0.02 ms of the main thread on DXVK,
  about 0.74 ms on a Windows driver that does not record command lists (AMD's).
  In the game, on one Windows PC (8 cores, 3440x1440) in a crowded spot in Thayd: about 80 FPS with DXVK, as on Linux,
  and about 60 with Windows' own Direct3D 11, whose driver there does not record them either (2026-12-28).
- **One platform to tune for.** WSMod's performance features are developed, measured and tuned on DXVK. On DXVK
  every player runs the same Direct3D 11, whatever the graphics card and driver, so what WSMod gains is what you get.
- **Smoother frames, especially on AMD.** With AMD's Direct3D 11 driver, many DX11 games get a general choppiness:
  micro-stutters and uneven frame pacing when you move or turn the camera quickly. This has been traced to a part of
  the Radeon Adrenalin driver called DXNavi. With DXVK, the game's drawing reaches the driver as Vulkan, which goes
  around that DX11 path entirely.

## Which DXVK: use dxvk-gplasync

There are two versions to choose from:

- **[dxvk-gplasync](https://gitlab.com/Ph42oN/dxvk-gplasync/-/releases) (recommended),** a community version of DXVK.
- [Standard DXVK](https://github.com/doitsujin/dxvk/releases).

Vulkan needs every shader compiled for the graphics card before it can draw with it. Standard DXVK compiles each new
shader the moment the game first needs it, and the game waits for it. In WildStar that shows up as bursts of heavy
stuttering in cities, when you enter a new place, and when new effects, spells or characters first appear. On AMD
cards it is bad enough to make standard DXVK worse to play than the game's own DX11.

dxvk-gplasync compiles those shaders **asynchronously**: in parallel, while the game keeps drawing. The DXVK
developers leave this feature out on purpose, for technical reasons and reasons of principle; dxvk-gplasync has it
out of the box, with nothing to set up.

The one visual downside: now and then you may see an object, texture or effect missing or white for a split second
the first time it appears, while its shader compiles. Each of those flickers would have been a hitch with standard
DXVK, and most players find the stutter far worse than the flicker. Use it with any graphics card: AMD, NVIDIA or
Intel.

## Install

1. **Install WSMod first** (see the [README](../README.md#install-into-a-client)). WildStar loads Direct3D from the
   Windows system folder by its full path, so without WSMod it does not use DXVK from the game folder, and with only
   part of it picked up the game may not start. Delete the two DLLs again if you uninstall WSMod.
2. **Download** the latest [dxvk-gplasync release](https://gitlab.com/Ph42oN/dxvk-gplasync/-/releases) (or
   [standard DXVK](https://github.com/doitsujin/dxvk/releases)). Take the release archive with the built `.dll`
   files, not the "source code". For standard DXVK, take the normal build, not "dxvk-native".
3. **Extract** the archive somewhere convenient. If it is a `.tar.gz`, [7-Zip](https://www.7-zip.org/) opens it
   (it may take two steps: the `.tar.gz`, then the `.tar` inside).
4. From its **`x64`** folder (not `x32`), copy **`d3d11.dll`** and **`dxgi.dll`** into the game's **`Client64`**
   folder, next to `WildStar64.exe` and WSMod's `version.dll`. By default that is
   `C:\Program Files (x86)\NCSOFT\WildStar\Client64\`.
5. **Start the game** as usual.

Both DLLs are needed, and both must be the 64-bit ones: with only one of them, or one from the `x32` folder, WSMod
leaves the game on Windows' own Direct3D and says why in `wsmod.log`.

**Installed by an add-on installer:** WSMod also takes DXVK's two DLLs from **`Client64\wsmod\mods`**, where an
add-on installer puts every DLL it installs. WSMod never loads `d3d8.dll`, `d3d9.dll`, `d3d10core.dll`, `d3d11.dll`
or `dxgi.dll` from that folder as a mod. The two must be in the same folder. If both `Client64` and `wsmod\mods` have
the pair, the one in `Client64` is used and `wsmod.log` says so. A `dxvk.conf` next to the pair in `wsmod\mods` is
the one DXVK reads (WSMod names it in the `DXVK_CONFIG_FILE` environment variable, unless that is set already).
DXVK in `wsmod\mods` does nothing without WSMod, so uninstalling WSMod alone puts the game back on Windows' Direct3D.

## Configure (optional): `dxvk.conf`

DXVK, dxvk-gplasync included, needs no configuration. To change one of its settings anyway, put a plain text file
named exactly **`dxvk.conf`** (not `dxvk.conf.txt`; turn on file name extensions in Explorer to check) in `Client64`,
next to the two DLLs. DXVK's [template `dxvk.conf`](https://github.com/doitsujin/dxvk/blob/master/dxvk.conf) lists
every setting, each commented out: remove the `#` at the start of a line to use it, and change the value after the
`=`. Only the settings that start with `dxvk.`, `dxgi.` or `d3d11.` apply to WildStar; ignore the `d3d9.` ones.
Restart the game after a change.

## WSMod's draw recording

The frame-rate gain DXVK makes possible comes from WSMod's `parallel_draws`, which records the game's draws on other
threads. It is on by default, like WSMod's other performance features (`pose_cull`, `occlusion_cull`,
`job_signals` and `texture_jobs`); they are still new, so if one gives you trouble, turn it off in
`Client64/wsmod/settings.ini`: in its section, change `enabled = yes` to `enabled = no`, then restart the game.

```ini
[parallel_draws]
enabled = no
```

The README's [settings table](../README.md#settings-wsmodsettingsini) says what each one does.

## Check that it works

- **`Client64/wsmod.log`** has the line
  `dxvk_load: the game loads dxgi.dll and d3d11.dll from the game folder (DXVK's) instead of the system's` (or
  `from wsmod\mods`), and once
  the game starts drawing, `dxvk_load: the game loads dxgi.dll from ...` and the same for `d3d11.dll`.
- **`WildStar64_dxgi.log`** and **`WildStar64_d3d11.log`** appear in `Client64`. DXVK writes them, so their being
  there means DXVK is running. Open `WildStar64_d3d11.log` in a text editor: near the top it names your graphics card
  and driver and the Vulkan extensions it uses.

## What to expect

- With standard DXVK, a stuttery first few minutes, and a stutter the first time you see each new place or effect,
  while the shaders are compiled and cached. With dxvk-gplasync, short pop-in instead.
- A higher frame rate in busy places, where the main thread is the limit: on DXVK, `parallel_draws` (see
  [above](#wsmods-draw-recording)) records the game's draws on other threads and leaves the main thread almost nothing
  to hand over.
- Smoother frame pacing when moving and turning the camera, most of all on AMD.
- FreeSync and G-Sync work. Windows 11 Auto HDR works.

## Update

Download the new release and replace `d3d11.dll` and `dxgi.dll` in `Client64` with the new ones. Keep your
`dxvk.conf`, if you made one.

## Uninstall

Delete `d3d11.dll` and `dxgi.dll` from `Client64`, then start the game: `wsmod.log` no longer mentions DXVK, and the
game is back on Windows' Direct3D 11. You may also delete `dxvk.conf` (if you made one), `WildStar64_dxgi.log` and
`WildStar64_d3d11.log`. Left in place they are harmless, just clutter.

## Troubleshooting

- **First, look at `Client64/wsmod.log`.** Its `dxvk_load:` lines say whether the game was given DXVK, and if not,
  why:
  - `only ... is in the game folder, not DXVK's pair` (or `in wsmod\mods`): copy both DLLs into the same folder.
  - `... is not a 64-bit DLL (DXVK's are in its x64 folder)`: copy them from the archive's `x64` folder.
  - `the game's DirectX loading is not the build this knows`: your `WildStar64.exe` is not build 16042, the one WSMod
    supports.
- **No `WildStar64_d3d11.log` appears** (a `WildStar64_dxgi.log` alone is not enough), so DXVK is not running:
  - No `Client64/wsmod.log` either: WSMod is not installed or did not load, and without it the game does not load
    DXVK's `d3d11.dll`. Install WSMod (see the [README](../README.md#install-into-a-client)).
  - `wsmod.log` is there but has no `dxvk_load:` line: the two DLLs are not where WSMod looks. They go in
    `WildStar\Client64\`, next to `WildStar64.exe` (or in `WildStar\Client64\wsmod\mods\`), not in the
    `WildStar\` folder above it.
  - `wsmod\mods holds DXVK's pair too; the pair in the game folder is used`: two copies are installed, and the one
    in `Client64` wins. Delete the one you do not want.
  - `wsmod.log` has a `dxvk_load:` line saying why not: see above.
- **The game does not start, or says it cannot start Direct3D:**
  - Check that your graphics card and driver support Vulkan: [GPU-Z](https://www.techpowerup.com/gpuz/) shows whether
    the Vulkan API is available. If not, update the graphics driver (DXVK needs a current one).
  - On NVIDIA cards: in the NVIDIA Control Panel, under Manage 3D settings, set **Vulkan/OpenGL present method** to
    **Prefer layered on DXGI Swapchain**. Its default, Auto, has been reported to keep DXVK from loading.
  - Overlays from launchers and drivers (the Steam overlay, the NVIDIA app or GeForce Experience overlay, AMD
    Adrenalin's overlay, Discord, RivaTuner/MSI Afterburner, OBS) can stop DXVK from loading on Windows. Turn them off
    to see if that is it.
  - Delete the two DLLs to get the game running again while you look.
