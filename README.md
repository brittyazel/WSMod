# WSMod

> Unofficial, fan-made project. Not affiliated with or endorsed by NCSOFT, Carbine Studios or the
> Bezgelor project. See the [Disclaimer](#disclaimer).

WSMod is a client-side mod loader for the WildStar client (`WildStar64.exe`, build 16042). It works only in
memory and never modifies a game file on disk. It is made of features, each switched on or off in
`wsmod/settings.ini` (see [Settings](#settings-wsmodsettingsini); the diagnostics in `wsmod/diagnostics.ini`), plus a way to add your own changes:

- **[DXVK on Windows](https://github.com/brittyazel/WSMod/blob/main/docs/DXVK.md)** (automatic; recommended for every Windows player). Copy DXVK's two DLLs into `Client64/` and
  the game runs its Direct3D 11 through Vulkan. WSMod's performance features are built and tuned on DXVK and do the
  most there: DXVK takes the drawing work off the game's main thread, which is what limits the frame rate in busy
  places, and on AMD graphics cards it also removes the DX11 driver's choppiness. WildStar normally loads Direct3D
  only from the Windows system folder, so without WSMod it would not use DXVK from its own folder. We recommend the
  [dxvk-gplasync](https://gitlab.com/Ph42oN/dxvk-gplasync) version, which compiles shaders without stopping the game,
  so there is no shader stutter. How to set it up: **[Running WildStar on DXVK under Windows](https://github.com/brittyazel/WSMod/blob/main/docs/DXVK.md)**.
- **Playing on a community server** (on by default). `custom_server` starts the game straight into
  [Bezgelor](https://bezgelor.com), or another server you set, with no launcher script; `args_fixer` makes the
  game accept a normal command line; `url_mapper` points the game's dead web addresses (store banners,
  crash reports, the login and patcher hosts) at Bezgelor. See
  [WildStar Custom Server](#wildstar-custom-server-the-loaders-base-feature).
- **Better graphics** (on by default). `ssao` adds ambient occlusion, which the game does not have; `shadows`
  makes the sun's shadows sharper and lets them darken the sky's light too; `terrain_fine_detail` gives the ground fine
  grain up close, where its stretched textures look blurred; `foliage` grows more
  grass and small plants; `cmaa2` smooths jagged edges better than the game's FXAA, in the same time.
- **Fixes for the game's own mistakes** (on by default). `asset_names` gives the game files it asks for by a wrong
  name and does without: textures of weapons, spell effects, props, and the picture for a lost connection.
- **A higher frame rate** (on by default). `job_workers` makes the game start fewer job-system worker threads,
  which otherwise spend much of each frame waiting for each other on CPUs with many threads, and has the main
  thread help with the scene's object update, and run the jobs it waits for, instead of waiting for the workers. `parallel_draws` (experimental) records the draws of the terrain, of the scene's models and of the shadow map on several threads at once instead of
  only on the main thread. `pose_cull` (experimental) leaves out the poses of characters
  that nothing on screen will show, and their shadows, and looks for the ground under the others less often. `occlusion_cull`
  (experimental) skips the props, ground and characters hidden behind nearer things. `parallel_sorts`
  (experimental) sorts two of the scene's lists without the game's job
  system, so its threads wait less for each other. `job_signals` (experimental) skips the job system's wake-ups that no thread waits
  for, which under Wine keep its one lock busy. `texture_jobs` (experimental) runs the texture loading's
  jobs on threads of WSMod's own, without the job system's lock, and starts the loads off the main thread. `script_checks`
  (experimental) looks less often for scripts that hang, and `bone_matrices` (experimental) works out the
  characters' bones without making the processor wait.
- **Diagnostics** (off by default), for mapping the game's protocol and rendering: `stack_dump`, `event_tracer`,
  `sender_tracer`, `packet_log`, `message_injector`, `frame_probe`, `light_probe` and `time_of_day`.
- **Mod DLLs** (`wsmod/mods/*.dll`) that can hook game functions by address and call back into the game.

Nothing is installed beyond one DLL: `version.dll` placed in `Client64/`.

## How it gets into the game

`WildStar64.exe` imports `VERSION.dll`, so a `version.dll` in its folder is loaded first. Ours forwards
every export to the real system DLL, then hooks the game's entry point. When the game starts, the hook
starts the features, loads the mods, and continues into the real entry point. See
[docs/ARCHITECTURE.md](https://github.com/brittyazel/WSMod/blob/main/docs/ARCHITECTURE.md).

## WildStar Custom Server (the loader's base feature)

`WildStar64.exe` expects its first command-line word to be `/auth` (the retail launcher starts it with no
program name). Started the normal Windows way, it opens the old launcher instead. The loader fixes this
itself: it hands the game the right arguments, so any way of starting `WildStar64.exe` works, and **the
default server is [Bezgelor](https://bezgelor.com)**.

The first time the game starts, the loader creates `Client64\wsmod\settings.ini`, the file that holds the
settings of every feature you play with, one `[section]` each (the diagnostics are in `diagnostics.ini` beside it). The Custom Server section looks like this:

```
[custom_server]
auth = bezgelor.com
auth_nc = bezgelor.com
patcher = bezgelor.com
language = en
settings_key = WildStar
realm_data_center_id = 9

supply_arguments = yes   (no = stop supplying arguments)
args =                   (the whole argument string instead, if you need one)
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
| `/auth host /authNc host ...`, or any line with `/auth` in it | exactly those arguments; `settings.ini` is ignored |
| `/lang fr` (no `/auth`) | the `settings.ini` arguments, then `/lang fr` |
| `/auth ...` with no program name (an old starter script) | unchanged, no hook installed |

Other rules: an existing file is kept as it is (an update of WSMod keeps your values, see below); unset keys keep the
defaults; only the game's own
calls see the rewritten line. A `settings.ini` that exists but has a mistake in it, whether a bad value or a
syntax error anywhere in the file, is refused (logged in `wsmod.log`) and nothing is supplied, so a typo never
connects you to the wrong server. That holds for an older version's file with a syntax error too: it is updated once
you have put it right.

## Settings (`wsmod/settings.ini`)

One file configures every feature you play with. Each feature has a `[section]` named after it, and every section
starts with `enabled = yes` or `enabled = no` to switch it on or off. The sections come in three groups, each under a
banner: server, graphics and performance. What is only for finding out how the game works or for debugging,
the diagnostic features and every feature's `debug_*` keys, is in `wsmod/diagnostics.ini` next to it, made the same way
the first time the game starts; nothing there is needed to play. The generated settings.ini has a comment above each
setting saying what it does; stripped of those, the banners and the other settings, it reads:

```
[custom_server]
enabled = yes
auth = bezgelor.com

[url_mapper]
enabled = yes

[args_fixer]
enabled = yes

[shadows]
enabled = yes

[ssao]
enabled = yes

[cmaa2]
enabled = yes

[terrain_fine_detail]
enabled = yes

[foliage]
enabled = yes
density_percent = 300

[job_workers]
enabled = yes

[parallel_draws]
enabled = yes

[pose_cull]
enabled = yes

[occlusion_cull]
enabled = yes

[parallel_sorts]
enabled = yes

[job_signals]
enabled = yes

[texture_jobs]
enabled = yes

[script_checks]
enabled = yes

[bone_matrices]
enabled = yes
```

`diagnostics.ini` has a section for each of `stack_dump`, `event_tracer`, `sender_tracer`, `packet_log`,
`message_injector`, `frame_probe`, `light_probe` and `time_of_day`, all `enabled = no`, and the `debug_*` keys of the features above.

| Feature | On by default? | What it does |
|---|---|---|
| `args_fixer` | yes | removes the program name from the front of the command line, which the game needs to start. It has no settings |
| `custom_server` | yes | supplies the client arguments for the configured server (see above) |
| `job_workers` | yes | three changes to how the game spreads its work over threads. The game starts one job-system worker thread per logical CPU, and they all take turns at one lock, so with many of them they spend much of each frame waiting for it, more so at long view distances: this starts fewer, by default one per physical core (`workers`: `auto`, the default, or a number from 1, capped at the logical CPUs and at 32, the game's own limit). Other code still sees every CPU. And when the game updates the scene's objects, a level at a time (parents before children), it hands each level to the workers and waits idle: this has the main thread update objects alongside them, and keeps levels of up to 16 objects on the main thread without waking the workers. And when the main thread waits for any other job the workers have not picked up yet, it runs the job itself instead of sleeping until one does (about 56 to 57.5 FPS in a busy city spot; creating the file `wsmod\main_helps_off` in the game folder leaves those waits to the game while it exists). On an 8-core, 16-thread CPU under Wine the first two together took one spot from about 68 to about 91 FPS. `parallel_draws`, `occlusion_cull` and `texture_jobs` follow it: every `threads` counts the main thread, and `auto` is as many as `workers` gives (with `job_workers` off, as many as the game's own workers: one per logical CPU), so with 8 workers a feature's work runs on the main thread and 7 threads of WSMod's; 0 is refused. `debug_log_levels = yes` logs every 10 seconds how many levels there were and how big, and how many job waits the main thread helped with |
| `parallel_draws` | yes | experimental. The game sends every draw to the graphics card from its main thread, which is what limits the frame rate. This records the draws of the terrain, of the main scene's models and buildings and of the shadow map on several threads at once (`threads`, the main thread counted: `auto`, the default, as many as the game's job system has workers, or a number from 1, 1 for the main thread alone, capped at the logical CPUs and 32) into Direct3D 11 command lists, which the main thread then only plays back. Each thread draws through its own copy of the game's renderer onto its own deferred context. In one spot at a 600 m view distance it took about 2 ms a frame off the main thread, about 13 FPS (84 to 97). Where the graphics driver cannot record command lists itself (AMD's on Windows), playing them back costs the main thread about what recording them saves; there the main thread records none and plays each piece back as soon as another thread has recorded it, so the two overlap (an empty file `wsmod\parallel_draws_other_playback` in the game folder plays them back the other way while it is there, to compare; DXVK records command lists itself, and runs WildStar on Windows too: see Install). Creating an empty file `wsmod\parallel_draws_off` in the game folder turns it off while the game runs, to compare; deleting it turns it back on. `wsmod\parallel_buildings_off` does so for the buildings alone. `debug_log_cost = yes` logs every 10 seconds how long recording and playing back took, how each thread's share went and what the locks cost; `debug_log_passes = yes` logs the game's render passes, how long each takes and what it draws |
| `pose_cull` | yes | experimental. The game works out the poses of many characters that nothing on screen will show, and this leaves them out. Some it works out only to tell how far away a character is, which is how it picks the detail of its textures: one that nothing drew is measured to its middle instead, as the game does for others (in one city spot, with the crowd behind the camera, 96.1 to 105.8 FPS; an empty file `wsmod\skip_distance_poses_off` in the game folder turns that off while the game runs, to compare). It also leaves out the poses and the shadows of characters when neither they nor their shadows can show: in one city spot about 1.6 FPS facing the crowd (55.9 to 57.5) and 11 with it behind the camera (72.7 to 83.9); an empty file `wsmod\skip_unseen_off` turns that off while the game runs. And it works the faces (their shape, eyes and blinks) of characters more than 40 m from the camera out about twice a second instead of every frame, about 2 to 4 FPS facing a crowd; an empty file `wsmod\skip_far_faces_off` turns that off while the game runs. And it does not look for the ground under a character again while it hardly moves: the game looks for it in every frame for a bone of most characters, about 265 times a frame facing a city crowd, and this keeps each answer for about a second (69.5 to 71.5 FPS there); an empty file `wsmod\reuse_ground_off` turns that off while the game runs. `debug_log_cost = yes` logs every 10 seconds how many were left out. (Up to 0.2.0 this was `parallel_poses`, which worked those first poses out ahead on other threads; a settings file's `[parallel_poses]` section does nothing now, so if you had turned that off, turn `pose_cull` off instead) |
| `occlusion_cull` | yes | experimental. The game draws every prop and piece of ground (terrain tile) inside the camera's view, even one hidden behind a building. This shrinks each frame's depth buffer on the GPU, reads it back a few frames later without waiting, moves it to the current camera, and has the game skip each prop, terrain tile and piece of far land it would draw that is entirely behind what that depth holds, just as it skips what is outside the view. What it hides behind something still casts its shadow. `hide_characters` (`yes` by default) does the same for characters, with what they wear and their effects: facing a wall with a city crowd behind it (212 of 222 characters hidden), 97.2 to 125.5 FPS; next to nothing where the crowd is in plain sight. An empty file `wsmod\hide_characters_off` turns that off while the game runs. It also leaves out of the sun's shadow map the props whose shadows cannot show: in one city spot about 4.6 FPS with the crowd behind the camera (92.9 to 97.6), nothing measurable facing it; an empty file `wsmod\skip_unseen_shadows_off` turns that off while the game runs. Anything in doubt is drawn; something that comes out from behind a moving thing can appear a frame or two late. In game (3440x1440) it found about half the props in view hidden in a busy city street, 91% behind a wall and about 30% in an open battle zone. Creating an empty file `wsmod\occlusion_cull_off` in the game folder turns it off while the game runs, to compare; deleting it turns it back on. `threads` (`auto`, the default, as many as the game's job system has workers, or a number from 1, capped at the logical CPUs and 32) is how many threads turn the last frame's depth into this frame's map, the main thread counted. In diagnostics.ini, `debug_log_counts = yes` logs every 10 seconds how many were in view and hidden, how old the depth was and what it cost; `debug_count_only = yes` counts without skipping anything. |
| `parallel_sorts` | yes | experimental. Every frame the game sorts two of the scene's lists by splitting each into tiny jobs on its job system (about 2,800 jobs a second in a busy city spot), and every job takes the job system's one lock, which all of the game's threads share. Their comparisons are cheap, so this has the game sort each list whole on the thread that asks, as it does short lists, in the same order. Standing in a busy city spot it took the frame rate from 55.1 to 56.9 (+3%) in an on/off comparison. (It also sorted the render queue's lists until 2026-12-20; once `job_signals` and `texture_jobs` had quietened the lock, the game's own sort did better, so that part was removed.) It does not change the dip when you first run into a place. It has no settings |
| `job_signals` | yes | experimental. When a job of the game's job system finishes, the game wakes the job's waiters (`SetEvent`) while it holds the job system's one lock, which all of its threads share, even when no thread is waiting. Under Wine such a wake-up costs about 20 microseconds (one with a thread waiting about 2), thousands of times a second: in a test run 80% of them had nobody waiting, 50 to 270 ms of the lock's time every second. This keeps each job's done event's state beside it and calls `SetEvent` only when a thread waits; the job is still marked done and signalled together, under the lock. In a test run it skipped about 78% of them, and the lowest frame rate when first running into a busy place went from 36-38 to about 40 (one run). Standing in a busy city spot, an on/off comparison (ten 30-second windows) gave 54.0 against 51.4 FPS (+5%). Turning it off needs a restart of the game; while the file `wsmod\job_signals_off` is in the game folder it signals every time again, as the game does, to compare. On Windows the saving is likely small. It has no settings; in `diagnostics.ini`, `debug_log_counts = yes` logs every 10 seconds how many signals, resets and waits it answered without the system's event |
| `texture_jobs` | yes | experimental. Every texture the game loads is a chain of five small jobs on its job system (reading the file's header, checking it, reading the rest, decoding it, making the texture), and each job takes the job system's one lock, which all of the game's threads share; running into a new place starts up to about 1,400 loads a second and crowds that lock. This hands the texture loader jobs of WSMod's own that answer the same calls and are kept without that lock: the header and decode work runs on threads of WSMod's, one less than `threads` and at least one (`threads` counts the main thread as the other features do, though it runs none of this work: `auto`, the default, as many as the game's job system has workers, or a number from 1, capped at the logical CPUs and 32), the file reads and the texture's making still run where the game runs them. With `start_loads_off_main = yes` (the default), the loads are also started (the file opened, its header asked for) on a thread of WSMod's instead of the main thread, so the main thread goes on at once; a texture can show up a frame or two later, and creating the file `wsmod\texture_starts_off` in the game folder starts them on the main thread again while it exists. The loading is the game's own code. With `job_signals` on too, running into a busy place for the first time went from a low of about 40 FPS to about 46 (one run). Turning it off needs a restart of the game. In `diagnostics.ini`, `debug_log_counts = yes` logs every 10 seconds how many texture jobs ran this way and how many loads were started on WSMod's thread, and `debug_check = yes` logs any texture job older than 10 seconds (a call the game makes that these jobs do not expect is always logged, once for each kind) |
| `script_checks` | yes | experimental. The interface and the addons are scripts, and the game stops one that hangs (after 15 seconds; some after 2.5). By a mistake in the game it looks for that at every single line of every script, about 1,450 times a frame in a city, and runs all scripts as if they were being debugged. This has it look after every 10,000 instructions, as was probably meant: a script that hangs is still stopped, and the scripts take less time. It has no settings |
| `bone_matrices` | yes | experimental. For every bone of every character that moves the game works out a matrix, and does so in a way that makes the processor wait for its own memory four times a bone: about 2.1 ms a frame over all threads facing a city crowd. This works out the same numbers, to the last bit, without the wait, in about a quarter of the time. It has no settings; an empty file `wsmod\bone_matrices_off` in the game folder turns it off while the game runs, to compare |
| `url_mapper` | yes | replaces web addresses in the game's `RealmDataCenter` table row (the banner host, the auth host and others) and in the game's own image (the crash report address, the default patcher host). Up to twelve rules, `replace` to `replace_12`, each `old text -> new text`; the old text has to match a whole string, and the new text cannot be longer than it. The defaults use nine and leave three for your own |
| `stack_dump` | **no** | a diagnostic: while the game is hung, create an empty file `wsmod\dump_stacks` in the game folder and every thread's call stack is written to `wsmod.log` |
| `event_tracer` | **no** | a diagnostic for mapping the protocol: every Lua event the game fires is written to `wsmod.log` with its arguments and the number of the server message being handled when it fired. `log_messages = yes` also logs every server message; `messages_only = yes` leaves out events that come from the interface or timers |
| `sender_tracer` | **no** | a diagnostic for mapping the protocol: every message the game sends to the server is written to `wsmod.log` with its number and the address in the game's code it was sent from. `stack = yes` adds the whole call stack |
| `packet_log` | **no** | a diagnostic for mapping the protocol: hooks the game's packet decrypt and encrypt functions and writes each packet's number, length and first `dump_bytes` bytes, in the clear, to `wsmod.log` (`incoming`, `outgoing`, `limit` choose what and how many; `full` lists numbers to show up to 65536 bytes of, `skip` lists numbers to leave out). The client's bundle packet 0x038c is shown as the message inside it (`unwrap`). Each connection's key is written once (`log_keys`) |
| `message_injector` | **no** | a diagnostic for testing the game's handling of one message: with `id` set, keeps a copy of the first message with that number (its first `size` bytes, default 256, 16 to 4096) and writes its bytes to `wsmod.log`; with `deliver = yes` it hands the game that copy again after `delay_seconds`, `count` times, optionally with `patch` edits (`0x10=2a000000`). A copy that points at other data can crash the game, the log says which words look like pointers |
| `frame_probe` | **no** | a diagnostic for mapping the game's rendering: while in the game, create an empty file `wsmod\capture_frame` in the game folder and the next `frames` frames (default 1, up to 8) are written to `wsmod.log`, one line per pass: its shaders, render targets, textures read, viewport, blending and depth. `python3 tools/frame_map.py wsmod.log` names the shaders, using the game's extracted `.sho` files. `detail = yes` also logs, for the first draw of each pass, every texture and sampler its pixel shader reads: size, format, the mips the view shows, filter, anisotropy and LOD bias |
| `light_probe` | **no** | a diagnostic for finding out why the game's light looks as it does: every `every_seconds` (default 10, 1 to 600), and when an empty file `wsmod\light_snapshot` is created in the game folder, one frame's lighting is written to `wsmod.log`: the sun's colour, direction and strength next to the sky's, a few lamps, the last colour pass, the constants behind them, and how long the graphics card took for each part. The picture is not changed. With `wsmod\ssao_off` and `wsmod\shadows_off` there, the times are the game's own |
| `time_of_day` | **no** | a diagnostic: day or night on demand, to look at the lighting. While the file `wsmod\time_of_day.txt` is there, the world stands at the time in it: `day` (noon), `night` (midnight), `22` or `22:30`. Delete it and the clock goes on where it would be by now. Only what you see changes; the server is told nothing |
| `ssao` | **yes** | ambient occlusion, which the game does not have: creases, corners and the ground under things get darker. The sky's light gets all of it, through the game's own ambient-occlusion slot, and the sun's and lamps' light gets a fifth of it; fog, water, particles and the interface are not touched. `strength` (percent, default 250) sets how dark; it looks 0.6 m around each point and reaches 300 m from the camera, but leaves and grass too far away to be told apart (from 12 m, wholly from 35 m) are left alone, where it only made shifting dark blobs. It is worked out with Intel's ASSAO for every pixel, which takes about 0.6 ms of a Radeon RX 7900 XT at 3440x1440, twice a frame. For checking it, and not for play: `debug_show_ao = yes` shows only the occlusion (the scene goes grey), and `debug_log_cost = yes` logs its GPU time |
| `cmaa2` | **yes** | smooths jagged edges with Intel's [CMAA2](https://github.com/GameTechDev/CMAA2) in place of the game's FXAA. FXAA looks for contrast in the finished picture and blurs across it, and at its higher levels mixes in the pixels around as well, so textures and small things get softer too, and it does not see an edge between two colours that are equally bright. CMAA2 follows each edge and changes only the pixels it runs through, in the same time (0.11 ms of a Radeon RX 7900 XT a frame at 3440x1440). On a large, sharp screen the two look much alike. Keep FXAA on in the game's settings: CMAA2 takes its place (its level then makes no difference), and with it off there is no smoothing at all. The interface is not touched. Like FXAA it does nothing against shimmer while the camera moves. It takes about 55 MB of the graphics card's memory at that size. It has no settings; an empty file `wsmod\cmaa2_off` in the game folder brings FXAA back while the game runs, to compare |
| `shadows` | **yes** | sharper, darker sun shadows. The game spreads its one shadow map over about 218 m of ground, so its shadows come out soft, and fades them out by 45 m. This gives what is near the player finer maps of its own, shows shadows further, and smooths their edges, sharp where a shadow meets what casts it and softer further away, as the sun's own are. The maps near the player are the characters', and the scenery's within about 40 m (4096x4096 over 80 m, about 2 cm a texel), that in the shade of tall trees too, which the game gives no shadow. The game's map gives the rest: what is farther, and the shade of the trees. `shadow_distance_m` (default 70, 45 to 90; 45 is the game's own) sets how far from the camera shadows show. They are as sharp at any distance (about 5 cm a texel): the game's map covers that ground already. A shadow takes away a tenth of the sky's light as well as the sun's, so shadows still show where the sun is weak (it goes through the game's ambient-occlusion slot, which only the shaders ssao draws with apply everywhere: fully only with ssao on). In the game's map only shadows cast from near the surface they fall on (within about 3 m) darken the sky's light, so tree canopies and roofs do not dim whole areas; around the player the scenery's do up to about 14 m above it, fading out by 22 m, and the characters' at any height. The player and the characters near them have a shadow map of their own (4096x4096; it and the scenery's take 32 MB each), a close-up of 26 m of ground around the player at about 6 mm a texel, so their shadows have a crisp edge where the big map's, about 5 cm a texel, has to be blurred. They also keep that darker shadow inside a tree's shadow. (On water their shadow falls on the ground under it, not on the surface itself, which the game lights another way.) The game's blob shadow, the soft dark disc it also draws under each character, is left out while the game draws real shadows: next to the sharp shadow it shows as a smudge around the feet. (With shadows turned off in the game's own options it is drawn as before.) Leaving the blobs out also saves time, and so does leaving out, with `pose_cull` and `occlusion_cull`, whatever casts a shadow only past where shadows fade out (`shadow_distance_m`). In one city spot, facing the crowd, the first gave about 3.7 FPS (58.1 to 61.8) and the second 4.5 more (to 66.3). Empty files `wsmod\skip_blobs_off` (the blobs show then) and `wsmod\skip_far_shadows_off` turn them off while the game runs. The shadow map is also drawn only every second frame and used again in the one between: shadows stay in place as the camera moves, and only what moves itself has its shadow one frame late (the player and the characters near them are drawn every frame, into their own map). The map of the scenery around the player is drawn in those frames between, on several threads with `parallel_draws`. The big map is drawn every frame while the camera turns fast, jumps or zooms its lens (but for every eleventh or so, for the scenery around the player). In the same spot this gave about 5 FPS (68 to 73, and about as much at 115 facing away from the crowd; measured before the characters near the player were drawn every frame, which takes a little of it back). An empty file `wsmod\reuse_shadow_map_off` turns it off while the game runs. For checking it: `debug_log_cost = yes` logs every 10 seconds the GPU time per frame of the game's shadow pass, our filter, putting its shadow into the lighting, and the whole frame, and the CPU time each feature's D3D11 hooks take, and how often the shadow map was drawn or used again. Can be on together with `ssao` An empty file `wsmod\shadows_off` in the game folder turns the feature off while the game runs, and `wsmod\ssao_off` turns `ssao` off; deleting it turns it on again. Shadows come from one direction, 45 degrees up, as in the game; with `skybox` on they come from its sun and moon |
| `terrain_fine_detail` | **yes** | fine grain on the ground up close. The game stretches each ground texture over 1 to 128 m of ground, so near the camera one of its texels covers many pixels and the ground looks blurred next to everything else, though the game already uses the textures' full resolution. Where the ground is that close, this reads the same texture again 8.5 times smaller, turned 21 degrees, keeps only its detail finer than the original's texels (that read less a blurred one) and adds it to the ground's colour and bumps. It fades in from where a texel spans half a pixel, so distant ground, the textures' colours and where each one shows are left as they were; it is a few percent of the terrain's own GPU time, about 0.5% of the frame's. It has no settings to play with; for checking it: `debug_show_detail = yes` tints the ground green where it is drawn with the grain and red by how much. Can be on together with `ssao` and `shadows` |
| `foliage` | **yes** | fuller grass and small plants. The game grows them itself on each 32 m square of ground near the camera, by what the ground's texture there grows: sparsely in most places, and it stops when a square's plants reach a fixed size, so the greenest squares lose more than half of theirs. This grows up to `density_percent` of the game's number (default 300, from 100 to 700) and raises that size. They grow only where the game's own rules let them, those that were there stay where they were, and roads and metal floors that have a few weeds of their own keep about that many. Solid things such as stones, bones, crystals and mushroom caps, which would visibly cut into each other, get only as many as fit: 140 sets of them have a highest density of their own, for 100 of them the game's. So do grasses that hide the ground, such as Algoroc's wheat, at about twice the game's number: more of them would only cost more. Sparse ground gets all of it. The small flat curls of Celestion, which all face one way in the game and nearly vanish when seen from the side, face any direction. Grass and other plants that the game turns all to the same angle turn up to 10 degrees to either side of it, so that a field still lies one way but its tufts are not all alike. Grass whose models lie nearly flat (45 of them, such as Galeras' long grass and the grass of Ellevar and Auroria) stands at about 45 degrees. Plants that took root behind a wall, inside a rock or under a floor and come out through it are left out. More plants cost the graphics card time and memory. An empty file `wsmod\foliage_off` in the game folder brings the game's own numbers back while it is there, to compare. For checking it: `debug_log_squares = yes` logs how many squares were grown, how big and how fast, and `debug_tune = yes` takes the density from the file `wsmod\foliage_density.txt` while the game runs |
| `lighting` | **no** | an experiment: light that comes from somewhere. In the game most of the light comes from the whole sky, even most of the sun's, so a shadow is hardly darker than the ground around it. This gives the sun some of that light back, so that shadows are darker than what the sun shines on, and lamps are stronger in the dark and weaker on bright ground. Half of the sunlight in the sky's light goes to the sun by day (none at night), and moonlight keeps a tenth of its strong blue (a dim sun of another colour keeps it). Where the night sky's own light is bright, about half of it goes, so that shadows in the moonlight are dark; a zone whose nights are dark already keeps it. A lamp outdoors is as strong as the ground can take without losing its detail, between 25% and 125% of the game's strength, and reaches 15% further; inside the same goes for the light on the room's floor, but no lamp there is made stronger than the game's. A room, or a cave, with more light on its floor than the shade outdoors has comes half way down to that; a darker one stays as it is. A bright sky is a little darker behind its clouds: in the game it is as bright as white, so they hardly show; and over Celestion's, which is a painting of treetops, a soft haze hides its coarse pixels by day. The suns are four times as bright, so that they shine. On the character screen the light is the game's own. See-through things and particles keep the game's light. Bright things also keep their shading and colour. The game adds up its light in 8-bit pictures, which cut off everything brighter than white, so a bright sky, the sun, lit screens and glints go flat, and their colour shifts. This makes those pictures 16-bit float and rolls the brightest colours off smoothly below white, each of red, green and blue by itself, so that bright ground keeps its detail; the very brightest go to white. That starts at 95% of white: darker colours are left as they were. The glow round bright things takes light up to twice white, so the sun, screens and glints glow more. How it looks is not a setting: its values were chosen together, and with those of `shadows` and `ssao`, which it looks best with. To compare, put an empty file named `lighting_off` in the `wsmod` folder while playing: the light is the game's own until you delete it. `lighting_lamps_off` does the same for the lamps alone. It uses more video memory (about 60 MB at 3440x1440) and some GPU time. For seeing what is cut off, in `diagnostics.ini`: `debug_show_clipped = yes` paints those pixels (yellow up to 1.25 times white, orange up to 2, red up to 4, magenta above, cyan for values that are not numbers). `debug_tune = yes` reads other values for the light from `wsmod\lighting_tune.txt` while the game runs, for working on them |
| `distance_render` | **no** | an experiment: distant mountains instead of a wall of white. In the game the world fades into the colour of the sky before your view distance, and behind it there are only flat shapes in that colour. With this the land goes on for about 2 km: made of the same rock, snow and grass as close by, mixed the same way, and lit by the sun, the moon and the sky like everything else, but in less detail without buildings, and with trees only if `lod` is on. So your view distance is how far you see those and the ground in detail, not where the world ends. Over its last quarter the ground goes over into the far land little by little, so that it does not change all at once as you walk; trees and buildings fade in and out within half a second as they come into reach and leave it, all parts of a building together, and are whole in between, not half see-through. Haze hides the land more and more, and over its last 250 m it fades into the sky. A light haze lies over the distance; the thick fog some places have of their own stays, and so does the haze under water. The land is read from the game's own files in the background, already while a world loads; until it is there, and where a map has none, the distance is the game's. It uses about 75 MB of video memory for the land and 20 MB more at 3440x1440, and costs next to nothing: on the maintainer's computer (a Radeon RX 7900 XT), facing mountains, no difference in the frame rate could be measured in two runs, as the game no longer draws a far land of its own. With `occlusion_cull` on, land hidden behind walls or hills is not drawn. So far looked at in Algoroc, Galeras and a city, on foot and from taxis, not on Windows. An empty file `wsmod\distance_render_off` in the game folder brings the game's own distance back while it is there |
| `lod` | **no** | an experiment, only with `distance_render`: trees, plants, rocks, coral, bones, buildings and large props on the distant mountains. The game draws nothing behind the view distance, and has no simpler versions of its models that could be drawn there cheaply. This makes some: flat pictures of each kind of tree and plant from eight sides, and simple shapes of rocks, canyon walls, buildings and what else is large (signs, ships, bridges), both finer for the largest ones, made on your computer from your own game files while a world loads (none are shipped, and none are written to the disk). They stand where the real ones stand, up to 2 km away, and each goes as the game's own comes up. The game leaves small things out long before the view distance, and those have theirs from there on. The loading screen stays until they are there. It takes about 350 MB of video memory |
| `godrays` | **no** | an experiment: beams of sunlight in the air where the sun comes through trees or past buildings. They show when you look towards the sun, and high up: none up to 8 m above your feet, in full from 26 m. Light is only ever added, and only where the air is sunnier than around it, so open places stay clear. None under water. Needs the game's own shadows turned on. About 0.4 ms of the graphics card's time a frame at 3440x1440 on a Radeon RX 7900 XT, and no difference in frame rate that could be measured there. Seen only in Celestion by day, under Wine and DXVK; not tried on Windows yet What flies more than 15 m above you leaves no streak of shade in them (nor, farther than about 40 m off, a shadow on the ground). With `skybox` on they come from its sun and moon, in full while that stands at least 38 degrees high and not at all below 27 |
| `skybox` | **no** | an experiment: a sky that goes round. The game's sun comes up, stops and goes down again on the same side, and its moon is up by day. With this the sun goes from the west to the east from 6 to 18 on the world's clock and the moon from the south to the north from 18 to 6, so day and night are as long as each other (about 1 hour 45 minutes each), and the sky gets light and dark with them. A planet, the stars and the nebulas go round as the sun does, the farther the slower. The rings are those of Nexus itself, seen from the ground: the moon goes round with the one it is in, and the nearer one passes in front of them, a little faster. `shadows` and `godrays` follow the sun and moon while this is on, and the light on things comes from there too if one of the two is on; without it shadows come from one direction, 45 degrees up, as in the game. Where the sun hands over to the moon the light goes out for a few seconds and comes up from the other side. Algoroc's two nebulas, small pictures over a large part of the sky, are smoothed and drawn smaller. A sky without a sun, as in a cave, stays the game's, and so does one with a single mood, as light at midnight as at noon, as many smaller places have. Only what you see changes: the server is told nothing. So far looked at in Algoroc. An empty file `wsmod\skybox_off` in the game folder brings the game's own sky back while it is there |
| `asset_names` | **yes** | a fix for a mistake of the game itself. It asks for 102 of its files by a wrong name (a folder misspelt `Missles`, a letter lost, a path pasted twice), does not find them and goes without: weapons without their own textures, spell effects and props that do not show. For the picture shown once the server has been silent for 7 seconds it even writes an error report into its `Errors` folder each time. This gives it the file that was meant, only when there is none by the name it asked for. Names whose right file is not certain are left as they are. `wsmod.log` says which files it gave, once each. In `diagnostics.ini`, `debug_log_missing = yes` also logs each file the game asks for that is nowhere |

- The file is created on the first start with every feature's defaults; its first line says which version of WSMod made
  it (`# WSMod <version> settings`), so keep that line. A feature that is missing from it keeps its default, on or off.
  Delete the file to get a fresh one.
- **After an update.** The first time a new version of WSMod starts, it renames `settings.ini` and `diagnostics.ini` to
  `settings.ini.<old version>.bak` and `diagnostics.ini.<old version>.bak` (`.unversioned.bak` for files from before
  0.2.0, whose first line has no version) and makes new ones with every new setting. Each value you changed in the old
  files is carried over, unless the setting is gone. A value that was only the old default, where the new version
  changed that default, takes the new default instead: in 0.2.0, the performance features that were off by default
  are now on, even in an older file that says `enabled = no`. To keep one off, set it to `no` again in the new file.
  `wsmod.log` says what was kept.
- Lines starting with `#` are comments. Yes/no values accept `yes`, `no`, `true`, `false`, `1` and `0`.
- A mistake in a key name or section name is warned about in `wsmod.log` and ignored. A syntax error rejects the whole
  file: features then run with their defaults, except the custom server, which does nothing.

## Layout

| Path | What |
|---|---|
| `src/proxy/` | the `VERSION.dll` stand-in (forwarding only, no logic) |
| `src/utils/` | small generic helpers with no dependencies: byte patterns, string helpers, the settings files' INI parsing, command-line splitting, growable arrays, a timer for periodic logs, atomic maximums, DXBC (shader bytecode) framing and checksum (host-tested) |
| `src/platform/` | everything that touches Windows, the game's code or Direct3D 11: memory writes, hooks, files, DLL loading, process facts, threads, stack traces, log, and the shared hooks features register with instead of hooking the same function each; the Direct3D 11 modules in `d3d11/`, those about the game's own code in `game/` |
| `src/startup.c` | the startup order (features, then mods) and the entry-point hook |
| `src/core/` | WSMod's own rules, with no Windows calls of its own: what a feature is and its settings files, the command-line step chain, the mod loader. It never names a feature |
| `src/features/` | one folder per feature, meaning a fix or an enhancement (`args_fixer`, `custom_server`, `url_mapper`, `stack_dump`, `event_tracer`, `sender_tracer`, `packet_log`, `message_injector`, `frame_probe`), built on core and platform; `registry.c` lists them |
| `src/fixes/` | the features that mend mistakes of the game itself (`asset_names`), each a feature like those in `src/features/` |
| `src/performance/` | the features that make the game run faster (`job_workers`, `parallel_draws`, `pose_cull`, `occlusion_cull`, `parallel_sorts`, `job_signals`, `texture_jobs`, `script_checks`, `bone_matrices`), each a feature like those in `src/features/` and held to the same rules |
| `src/graphics/` | the features that change how the game renders (`ssao`, `cmaa2`, `shadows`, `terrain_fine_detail`, `foliage`, `lighting`, `distance_render`, `lod`, `godrays`, `skybox`), each a feature like those in `src/features/` and held to the same rules; those that change how things are drawn share the Direct3D 11 hooks in `src/platform/d3d11/` |
| `include/wsmod_api.h` | the interface mods are written against |
| `examples/` | example mods; `example_trace_c/` (C) and `example_trace_cpp/` (C++) are templates |
| `libs/minhook/` | MinHook (BSD-2), the detour engine; see its `SOURCE.md` |
| `tests/` | the host unit tests, laid out like `src/` (`tests/graphics/ssao/test_rounds.c` tests `src/graphics/ssao/rounds.c`), their shared `support/`, and the Wine integration test in `wine/` |

## Build and test

Needs [Meson](https://mesonbuild.com) and Ninja, `x86_64-w64-mingw32-gcc` (MinGW-w64), a native `gcc`, and (for the integration test) Wine.
`x86_64-w64-mingw32-g++` is optional: without it the C++ example mod is skipped. The shaders are compiled ahead
into headers that are checked in, so building needs no shader compiler; `tools/build_shaders.py` remakes them
after a change to a `.hlsl` file (it runs Microsoft's `fxc.exe`, under Wine on Linux).

```
meson setup buildDir --cross-file cross/mingw64.txt
meson compile -C buildDir                  # buildDir/version.dll and the example mods
meson test -C buildDir --suite host        # unit tests of the host-testable core and feature modules, with ASan/UBSan
meson test -C buildDir ssao/rounds         # one module's tests
meson test -C buildDir --suite wine        # proxy + entry hook + mod hook + settings, against a stand-in program under Wine
```

`buildDir/version.dll` is the file you install. The Wine test uses a throwaway Wine prefix
(`WSMOD_WINEPREFIX`, default `~/.cache/wsmod-wine-prefix`) and a small stand-in program, **not the game**.
The example mod hooks the function whose RVA is in the environment variable `WSMOD_TRACE_RVA`.

## Install into a client

1. Build it (see above) or download a [release](https://github.com/brittyazel/WSMod/releases) and check it against `SHA256SUMS` (see [docs/RELEASING.md](https://github.com/brittyazel/WSMod/blob/main/docs/RELEASING.md)). Keep `THIRD_PARTY_NOTICES.txt` with it if you share it.
2. Copy `version.dll` into the game's `Client64/` folder, next to `WildStar64.exe`.
3. Start `WildStar64.exe` as usual (double-click, Steam, or Bottles). The first start creates
   `Client64/wsmod/settings.ini` with the Bezgelor defaults and the game goes straight to that server.
4. Optional: edit `settings.ini` (see above), or drop mods into `Client64/wsmod/mods/`.
5. Recommended on Windows, with any graphics card: run the game on DXVK (Direct3D 11 through Vulkan), which WSMod's
   performance features are built and tuned for. Copy the 64-bit `d3d11.dll` and `dxgi.dll` of
   [dxvk-gplasync](https://gitlab.com/Ph42oN/dxvk-gplasync/-/releases) into `Client64/`; it needs no configuration.
   The game itself loads Direct3D from the Windows system folder; WSMod has it load these two instead when both are
   there (`wsmod.log` says so). An add-on installer may put them in `Client64/wsmod/mods/` instead, which WSMod also
   reads; it never loads them as mods. Delete the two files to go back. Step by step: [docs/DXVK.md](https://github.com/brittyazel/WSMod/blob/main/docs/DXVK.md).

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
- **The game does not start, or stutters, on DXVK:** see the troubleshooting in [docs/DXVK.md](https://github.com/brittyazel/WSMod/blob/main/docs/DXVK.md#troubleshooting).
  Deleting `d3d11.dll` and `dxgi.dll` from `Client64/` (or `Client64/wsmod/mods/`) puts the game back on Windows' own Direct3D.
- **Antivirus flags `version.dll`:** proxy-DLL loaders look like injectors to heuristic scanners (see [docs/RELEASING.md](https://github.com/brittyazel/WSMod/blob/main/docs/RELEASING.md)), so a
  false positive is possible. Build it yourself from source if in doubt, or compare against the checksum
  published with a release.

## Addresses

Everything is an RVA (offset from the image base), so a relocated image does not matter. A decompiler
address minus `0x140000000` is the RVA.

## Status

Tested in the real game on Windows 11 and under Wine/Bottles (with DXVK): the proxy loads, the entry hook
fires, the default `settings.ini` starts the client straight into Bezgelor with no launcher script, and
`ssao`, `shadows`, `terrain_fine_detail` and `job_workers` work in play. The experimental performance features,
on by default, have been played with on Windows 11 (AMD, on its own Direct3D 11 and on DXVK) and under Wine/Bottles,
and a player has run them on an NVIDIA card's own Direct3D 11 on Windows; not yet on an Intel graphics card. Reports of problems are welcome: each one turns off with
`enabled = no` in its section of `settings.ini`.

Verified only against the stand-in program under Wine: mod hooks. No mods ship yet.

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
  bundled in `libs`; its licence is in [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt)).

## License

The loader is released under the [MIT License](LICENSE); every source file carries an
`SPDX-License-Identifier: MIT` header. `libs` is MinHook, which keeps its own BSD-2-Clause
license, and Intel's CMAA2, which keeps its Apache 2.0 license (see their `LICENSE.txt`). This project contains no game code or game files.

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
