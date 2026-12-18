# Architecture

## Startup sequence

```
WildStar64.exe starts
  Windows loads its imports, including our version.dll        (src/proxy)
    DllMain: open log, load the real system version.dll, hook the exe's entry point
  ... all other DLLs finish initialising ...
  the game's entry point runs -> our entry_detour             (src/startup.c)
    1. load wsmod/settings.ini     (core/settings.c; created from the features' defaults if missing)
    2. run each feature, in order  (startup.c, over the list in features/registry.c:
                                    args_fixer, custom_server, winhttp_timeout, url_mapper, stack_dump, event_tracer, sender_tracer, packet_probe, packet_log, message_injector, frame_probe;
                                    then the list in performance/registry.c: job_workers, parallel_draws;
                                    then the list in graphics/registry.c: ssao, shadows, terrain_fine_detail), skipping any with enabled = no
    2b. show the game its command line (core/command_line.c: runs the steps the features added, once)
    3. apply wsmod/patches.ini     (manifest.c -> patch.c -> memory.c)
    4. load wsmod/mods/*.dll       (mod_loader.c), calling each WSModInit(api)
    5. jump to the original entry point
```

Why the entry point: `DllMain` runs under the Windows loader lock, before other DLLs are initialised,
so loading mods or reading files there is unsafe. By the time the entry point runs, none of that applies.

## Modules (one job each)

The code has one dividing line: **tools versus what is done with them.** The core and platform provide the
means to change the game (hooks, patches, mods, a startup order); a feature (a fix or an enhancement) is one
specific change made with those means. Features never live inside the core, and the core never names a feature.

Four layers, each allowed to use only those above it in this list:

- `src/utils/`: small generic helpers. They depend on nothing else in the project (no Windows headers, no
  platform, no core, no features), so any layer may use them, and the unit tests build them natively.
- `src/platform/`: the raw base. Every call into Windows, the game image, memory or hooks lives here and is
  exposed as a small checked API with no policy in it. It never includes core or features.
- `src/core/`: the machinery: the patch engine, the manifest parser, the mod loader. Built on utils and
  platform. No Windows headers, and it never includes a feature.
- `src/features/<name>/`: one folder per feature, built on core, platform and utils. A feature may include Windows headers
  (to write the detour for a system API) but never another feature. `src/features/registry.c` is the one place that
  lists them all.
- `src/performance/<name>/`: the same, for the features that make the game run faster (`job_workers`,
  `parallel_draws`). Same rules as
  `src/features/`, and a performance feature includes no feature from any of the three folders.
  `src/performance/registry.c` lists them.
- `src/graphics/<name>/`: the same, for the features that change how the game renders (`ssao`, `shadows`,
  `terrain_fine_detail`). Same rules as `src/features/`, and a graphics feature includes no feature from any of the
  three folders. `src/graphics/registry.c` lists them.
- `src/startup.c`: the startup order (features, then patches, then mods) and the entry-point hook. It is
  orchestration, so it is the one file allowed to use both core and features (all three registries). The proxy (`src/proxy/`) calls only
  `wsmod_startup_install()` and knows neither.

`scripts/check_layering.sh` (run by `meson test --suite host`) enforces these include rules.

**Utils** (`src/utils/`)

| Module | Job |
|---|---|
| `byte_pattern` | parse `48 89 ?? 5C` patterns and match them against bytes |
| `cmdline` | read the first word of a command line and tell a switch from a program name |
| `text` | trim / comment stripping / case-insensitive compare |
| `ini` | parse `[section] key = value` text; look up values by section and key, yes/no values, whole numbers in a range (or `auto`), typo detection |
| `dxbc` | check a shader's DXBC container, find a chunk in it, and work out (and write) its checksum, which D3D11 checks before it makes a shader from changed bytecode |

**Platform** (`src/platform/`)

| Module | Job |
|---|---|
| `game_image` | image base, entry RVA, RVA to pointer (bounds-checked), exe folder/name |
| `memory` | write to code pages (protect, copy, restore, flush) |
| `game_messages` | the one hook on the game's message handler: features register observers that run before and after each message, and one can have the game handle a message of its own (checks the function's first bytes before hooking) |
| `hook` | detours by RVA or by exported system function, a thin wrapper over MinHook |
| `d3d11_hooks` | one set of hooks on the game's Direct3D 11 device (`D3D11CreateDevice`, then by address the device's `CreatePixelShader`, `CreateVertexShader` and `CreateTexture2D`, the immediate context's four draws and two `OMSetRenderTargets` calls), shared by the features that change the rendering: each registers a listener, and one listener's draw callback can swap the pixel shader for that draw. The draw being made (which call, and its arguments) can be asked for during the callbacks, and made again without the hooks (`wsmod_d3d11_redraw`), for a feature that draws one of the game's draws into a target of its own. Draws on a deferred context given to `wsmod_d3d11_watch_deferred` (the game's draws that `parallel_draws` records on other threads; the deferred contexts' draw calls are hooked too when they are not the immediate context's) go only to a separate, thread-safe callback, `before_recorded_draw`, which can swap the pixel shader too; the other callbacks see the immediate context's draws only. After such draws are played back on the immediate context, `wsmod_d3d11_played_back` tells each listener's `after_played_back`, for a listener that notes when the game draws into its targets (`ssao`, `shadows`). MinHook cannot hook a function twice, so without it two such features could not be on together |
| `files` | install-folder paths; read, list, test for and create (never overwrite) text files |
| `dll` | load a DLL and look up its exports |
| `process` | the real command line, and the machine's physical cores |
| `game_command_line` | shows the game a different command line: the `GetCommandLineW` hook |
| `stack_trace` | log call stacks: this thread's, one that starts at saved registers (an exception's), or every thread's, with an optional per-frame callback (diagnostic tool; changes nothing) |
| `encoding` | UTF-8 to UTF-16 conversion |
| `log` | append-only `wsmod.log` |

**Core** (`src/core/`)

| Module | Job | Host-tested |
|---|---|---|
| `feature` | the contract a feature implements (`WSModFeature`: its name, default settings, known keys and an `apply` function) | n/a (header only) |
| `settings` | read or create `wsmod/settings.ini` from the features' defaults, parse it, warn about typos, hand each feature its section | no (the parsing is `utils/ini`, which is) |
| `command_line` | the chain of steps that change the command line the game sees: features add steps, startup commits them once (one hook, however many features) | no |
| `manifest` | parse `patches.ini` into patch records | yes |
| `patch` | check `expect`, then write; refuse on mismatch; apply a whole manifest file (read, parse, apply, log) | no |
| `mod_loader` | find and load mod DLLs, build the `WSModApi` table | no |

**Startup** (`src/startup.c`): orchestration only. It hooks the game's entry point; when that runs it loads the settings, then calls, in order, every feature in `features/registry.c`, then every one in `performance/registry.c`, then every one in `graphics/registry.c` that is not switched off (the graphics features run last, so `frame_probe` has hooked D3D11 before them), then `wsmod_command_line_commit` (which runs the command-line steps the features added), then `wsmod_patch_apply_file`, then `wsmod_mod_loader_load_all`, then the game. It does no work itself. Acts only inside `WSMOD_TARGET_EXE`. Not host-tested.

**Features** (`src/features/`), the **performance features** (`src/performance/`: `job_workers`, `parallel_draws`) and **graphics features** (`src/graphics/`, from `ssao` down)

| Feature | Job | Host-tested |
|---|---|---|
| `args_fixer` | removes the program name from the front of the command line (the game expects its first argument there, or it falls into launcher mode and exits). Adds one command-line step (rule in `strip_program_name`) | the rule |
| `custom_server` | the Custom Server setting: read its `[custom_server]` settings and add a command-line step that supplies `/auth` and the other arguments when the line has no `/auth` (its settings in `options`, the rule in `cmdline_supply`). Runs after `args_fixer` | parts: `options`, `cmdline_supply` |
| `url_mapper` | on by default, with the Bezgelor rules written into `settings.ini`. Replaces web addresses: in the `RealmDataCenter` row (hooks the row lookup, rules applied to the strings it points to) and in the game's image (searched at startup). The new text may not be longer than the old | its settings, `options` |
| `winhttp_timeout` | off by default. Hooks `WinHttpOpenRequest` and sets time limits on every request the game opens, so a request the server never answers cannot block the game forever (the cause of the exit hang) | its settings, `options` |
| `stack_dump` | off by default. Diagnostic: when `wsmod/dump_stacks` appears, log every thread's call stack, and for the main thread the objects its registers point to (`object_dump`) | no |
| `event_tracer` | off by default. Diagnostic: hooks the game's message handler and its event firer, and logs each Lua event with its arguments and the server message being handled (the argument text is `event_format`; a hook is installed only if the function starts with the bytes this build is known to have) | its settings, `options`; the argument formatter, `event_format` |
| `sender_tracer` | off by default. Diagnostic: hooks the two functions the game sends its messages through and logs each message number with the address it was sent from, optionally the whole call stack. Same prologue check | its settings, `options` |
| `packet_probe` | off by default. Diagnostic: hooks the function that takes each decoded server message and logs its number and a raw dump of the objects it is handed, to learn how a received message reaches the game's code. Same prologue check | its settings, `options` |
| `packet_log` | off by default. Diagnostic: hooks the game's packet decrypt and encrypt functions (one cipher object per connection) and logs each packet's number, length and first bytes in the clear, plus each connection's key once. Lists of numbers to show in full or skip; the client's bundle packet is shown as the message inside it. Same prologue check | its settings, `options`; the number lists, `number_list`, and the bundle frame, `packed_world` |
| `message_injector` | off by default, and does nothing until `id` is set. Diagnostic: keeps a copy of the first message with that number (bytes and pointer-looking words go to the log) and, with `deliver = yes`, hands the game the copy again after a delay, optionally with edits (`patch`, parsed by `message_patch`). Built on `game_messages` | its settings, `options`; the edit parser, `message_patch` |
| `frame_probe` | off by default. Diagnostic: hooks `D3D11CreateDevice` and the DXGI factory, then by address (from the vtables) the device's texture and shader creation, the context's draws, clears and copies, and the swap chain's `Present`. Numbers every texture, view and shader as it is made (`object_ids`; shaders by their DXBC checksum) and, when `wsmod/capture_frame` appears, logs the next frames pass by pass (`frame_record` merges draws with the same state); with `detail`, also the textures (size, format, mips the view shows) and samplers (filter, anisotropy, LOD bias and range) the pixel shader of each pass's first draw reads | its settings, `options`; the numbering, `object_ids`, and the pass record, `frame_record` |
| `job_workers` | on by default. Two changes to the game's job system. Hooks `GetSystemInfo`; when the caller is the one place the job system sizes its worker pool (return address RVA 0x1c80d7 in `FUN_1401c80a0`, build 16042, its bytes checked before hooking), the processor count is lowered to `workers` (`auto`, the default, or 0 in older settings files: half the physical cores, counted by `process`, at least 2), never above the game's own count; every other caller gets the real answer. The workers and the main thread share one spin lock on the job queue (`PTR_140c63758`); on 16 logical CPUs about a fifth of the main thread's time in the game's code was spent spinning on it. `level_dispatch`: the game updates its scene objects a level at a time (`FUN_140310730`; an object's level is its depth in its parent chain), and for each level of more than one object starts a job (`+0x228`, vtable `+0x58` = `FUN_1401c6f60`) that runs the update loop `FUN_140310e70` once on every worker, then waits on it (`+0x70` = `FUN_1401c73a0`) without doing any of the work, as the job system only lets worker threads help while they wait: two thread wake-ups a level, most of the main thread's sleeping. The 47-byte hand-off at RVA 0x3109ea (bytes checked first) is replaced with a call to `run_level`, which starts the job, runs the update loop on the calling thread too (the loop takes its objects one at a time with an atomic counter, so any number of threads may run it), then waits; levels of up to 16 objects run on the calling thread alone, as the game does for one (the levels seen in play were either 15 objects or fewer or several hundred). `debug_log_levels` counts the levels by size | its settings and the worker count, `options`; the level hand-off, `level_dispatch` |
| `parallel_draws` | off by default (experimental). Records the draws of the terrain and of the main scene's models on several threads into D3D11 command lists. Hooks the terrain loop `FUN_1403613f0` and the tile draw `FUN_140383920`, and the render queue's runner `FUN_1407c2170` and six handlers' draws (bytes checked): while the terrain loop runs, each tile draw is only noted; while the runner runs pass 0 of the main scene (the call returning to RVA 0x360368), each batch a handler would draw is only noted (with a copy of its items), and the models' batches (`FUN_1403283c0`) are recorded when they come in one run, the other handlers' drawn before and after them as the runner would have (the shadow map's pass 0 stays on the main thread). The noted calls are split among the main thread and `threads` recording threads (`auto`: half the physical cores, at least 2, as `job_workers`), the model batches by weight (items + 6 a batch, as measured), each drawing its share through its own `renderer_copy` onto its own deferred context, and the main thread plays the command lists back in order with `ExecuteCommandList(..., TRUE)`; too few to share out are drawn directly. The game reaches its renderer (the D3D11 wrapper `C_140b61270` at `PTR_140c65670`, 0x21e0 bytes, 95 methods) only through its vtable (2,108 calls, no direct field access), so `router` swaps the object's vtable for 95 thunks that read a TLS slot from the TEB (`gs:[0x1480 + 8 * index]`) and send the call to the calling thread's copy, or to the original method when there is none. A copy is a byte copy of the renderer taken at the fork with its context fields (`+0x18d0`/`+0x18d8`) pointing at the deferred context, its lock (`+0x18e0`) free, its own references on the counted game objects in its state cache (20 texture views at `+0x1e30`, 20 samplers at `+0x1ef8`, shaders at `+0x1ff0`/`+0x2008`/`+0x2018`/`+0x2028`), and its own ring of 64 KB dynamic constant buffers in place of the game's pools (vtable slots 32-35, the vertex and pixel shaders' Begin/End, `ring_plan` places the constants); `context_state` copies the immediate context's D3D11 state onto each deferred context, so the copied cache matches what is bound. After playback the renderer's six running counts (`+0x470` to `+0x488`, totals that every draw adds to and a later pass reads) get what the copies' counts grew by: without it the main scene's models came out black. Shared structures are guarded while threads record: the three state-object maps (`+0x1c38`, `+0x1ca0`, `+0x1df0`) are read by the state flush `FUN_140279030` under a shared lock when a lookup first (the flush's own hash and compare functions) finds every state it wants, and under the exclusive lock, synced with the original's headers, when it may add one; and the game's code that makes or loads things on first use runs under one lock (taken again by the thread that holds it) when there is something to make (`game_locks`): the texture-view, sampler, input-layout and shader getters, the resources' resolves that finish a streamed load (three texture kinds and four buffer classes: a pending loader field), and a texture handle's resolve and texture getter. The tile draw keeps a running sum in the stack slot after its sixth argument, so it is called with a seventh. Each deferred context is given to `d3d11_hooks` (`wsmod_d3d11_watch_deferred`), so `terrain_fine_detail` still draws the terrain it records with its grain, and `ssao` and `shadows` are told after playback. An off switch file (`wsmod\parallel_draws_off`) puts the renderer's vtable back while it exists; a vectored exception handler logs the first access violation on a recording thread with its stack. `debug_log_passes` (`pass_census`) times and counts the runner's calls by call site, pass and handler | its settings, `options`; the renderer, its readiness and the off switch, `game_renderer`; the threads and a fork, `recorders`; sharing calls out and the count sums, `work_plan`; the state flush's lock, `state_maps`; the terrain, `terrain`; the model pass, `render_queue`; the cost log, `record_cost` (`lock_cost`); the copies, `renderer_copy`; the thunks, `router`; the D3D11 state copy, `context_state`; the lazy code's lock, `game_locks`; the constants' placing, `ring_plan`; the pass census, `pass_census` |
| `ssao` | on by default. Ambient occlusion: listens to `d3d11_hooks` for the device, its pixel shaders (marks the game's lighting shaders, found by checksum in `lighting_shaders`) and the context's draws. At a LightSunSkyPS draw it copies the game's camera constants (projection only) from its cb0 on the GPU and keeps its depth and normal views. A round is the game's lighting draws on one target through one viewport; only rounds that cover the whole target and read the hardware depth light the scene (character portraits and water are left alone). At each such round's first LightSunSkyPS draw (the first that really reads the normals and depth: FillPS draws can still have an earlier pass's textures bound) it saves the pipeline state, draws occlusion out to 300 m (the detail look below to 100 m), fading from half of that (its depth turned into distance as (y + z) + y * (depth - 1) rather than the game's depth * y + z, which far away loses as much to rounding as the depth buffer's own step; and its bias raised by four of those steps; its kernel turned by a 4x4 pattern, around the geometry's normal worked out from the depth beside each pixel: the G-buffer's normal carries the textures' bumps, which made flat ground occlude itself in blotches) and a depth-aware blur, multiplies the result into the alpha of the G-buffer's normal texture (which LightSunSkyPS applies to sky light only), and puts the state back; when the round ends the alpha is restored from a copy. With `direct_light_percent` (default 50) the sun's and lamps' light gets part of the occlusion too: the lit image is copied when the occlusion goes in, and at the round's end a pass multiplies the light the round added by m = lerp(1, ao, share), keeping what was there before from the copy (the sky, far land, the round's first half); the alpha gets ao / m, so the sky's light still ends at ao. The finished occlusion is kept in a texture of ours and reused by later rounds (the game splits each lighting round in two, and relights the scene for clutter) until the game draws into the normal texture again (it follows the binds through `d3d11_hooks`' `OMSetRenderTargets` callback, and a bind without a draw keeps it); a round that reuses it runs one cheap pass instead of three. With `half_resolution` (off by default) the occlusion and blurs run at half the screen's size and the last pass brings them back up, weighting texels by depth so nothing bleeds across edges. A second, short-radius look (50 cm; off with `detail_strength = 0`) runs at the screen's size, its kernel turned by a 4x4 pattern that a 4x4 depth-aware average evens out, and the last pass multiplies it in: one radius cannot see both roofs and the gaps between grass blades. Only the odd LightSunSkyPS variants apply that alpha, so while it holds the occlusion each even variant the game draws is drawn with its odd partner (the game's own, or made from the bytecode that follows the even one in the game's copy of the shader file, checked by checksum). Shaders in `ssao.hlsl`, compiled ahead into `ssao_shaders.h` by `tools/build_shaders.py`. `frame_probe` hooks the same functions itself, so the two cannot be on together | its settings, `options`; the shader lookup, `lighting_shaders`; which draws make a round and which rounds light the scene, `rounds` |
| `shadows` | on by default. Sharper sun shadows: listens to `d3d11_hooks`. While the game renders its shadow map, each draw gets a viewport `scale` times larger, placed so the ground within the shadows' reach of the camera fills the map; at each lighting draw that reads the map, a compute pass (`shadows.hlsl`, compiled into `shadows_shaders.h`) copies the lighting's cb1 with its two map rows changed to match (and the reach, fixed at 100 m and cut to what the game's map covers), and the draw gets the copy; `after_draw` puts back the viewport and cb1. The camera's place in the map and the uv a metre come from cb1 rows 11-14 read back each frame (three staging buffers, never waited on), together with how far the camera is from what it looks at: a second compute pass (`probe_cs`) reads the lighting's hardware depth at 7x7 points around the middle of the screen, and the reach becomes at least 1.4 times the nearest, in 2 m steps that grow at once and shrink only a step late (each change of reach moves every shadow edge), so a camera zoomed far out from the character keeps its shadow. The draws into the map also get the game's rasterizer state with its constant depth bias divided by the zoom (states made once and kept); the zoom is fixed when the game binds the map to render it, so the map and its lookup always agree. It marks the pixel shaders that declare a comparison sampler as they are made (`shader_scan`; in the game only the shadowed LightSunSkyPS variants do), and recognises the shadow map when it is bound as a depth target (an R16 depth texture, square, 1024 or larger). With `debug_log_shadow` it reads back the shadowed lighting's cb1 and cb0 every 10 seconds, and every minute the vertex-shader constants, depth bias and viewport of the first draws that render the map, and logs them, and any draw that has the map bound with a pixel shader that is not marked (by its checksum). When the file `wsmod\dump_shadow_draws` is made it logs every draw of the next shadow pass (the census): the call and its counts, the vertex and pixel shaders by checksum (noted as the game makes them), the binding of each of the vertex shader's cb0-3 (first constant, count, buffer size; cb2 is the bone palette, 240 rows declared by every ModelVS variant), its cb1 rows and cb2's first three, and the lighting's constants (the camera's place) right after; it deletes the file. It is for finding which draws are characters. The shadowed lighting draws that read the hardware depth and cover the whole target get our shadow instead of the game's lookup: every shadowed LightSunSkyPS variant takes its shadow as lerp(its 3x3 lookup, G-buffer t2.z, fade) and skips the lookup once the fade reaches 1, and reads t2.z for nothing else. So `filter_ps` works the shadow out (a 16-tap disk of bilinear comparisons turned per pixel, each tap's depth on the surface's plane from the G-buffer normal, less a texel of that plane's slope so a bilinear comparison does not shade a steep face with itself in stripes, and a 16-tap search for what casts the shadow that widens the disk with the distance from it; the disk is never narrower than 1.5 of the map's texels) with the game's fade toward t2.z into the red channel of an R8G8 texture, and into its green the shadow that takes sky light (only where the search found the caster at most 3 m off the receiving surface, its gap along the sun's ray times the cosine to the surface's normal, fading out over 2 m more, and none of the game's baked shadow; or the darker of that and the characters' own shadow from the character map); `compose_ps` writes that into the blue channel of a copy of the G-buffer texture (and, with `shadow_darkness_percent`, scales the copy's alpha, the game's ambient-occlusion slot, by the green channel); and the draw gets the copy as t2 and a second cb1 copy from the refit's compute pass whose fade leaves the game's lookup out. The game's G-buffer is never written, so ssao's alpha in it (ssao listens first) comes along in the copy. The shadow is worked out again for each new shadow map and when the scene's depth is bound for writing (or the G-buffer texture as a target together with a depth target); the copy whenever anything binds the G-buffer texture as a target. With `map_size`, the same `CreateTexture2D` hook makes the game's shadow map (R16 depth, square, 1024 or larger, no data) that many texels across, and every draw into it gets the game's viewport scaled to fill it (by the map's size over the game's viewport, so a game that sized its viewport from the map is not scaled twice), with the zoom on top (at most 16384 texels across, the GPU's viewport limit), its depth bias divided by both, and the whole map as its scissor rectangle if the game's state has one; if the larger texture cannot be made, `d3d11_hooks` makes the game's. The game's blob shadow texture (a soft disc it draws under each character) is recognised as the game makes it, through `d3d11_hooks`' `CreateTexture2D` hook, by a hash of its full-size level (`blob_shadow`), and made from clear texels instead (all 0, as the corners of the game's own disc; white drew the whole square black). The zoom maths (the scale for the reach, never further than the game's; the reach for the camera's distance and its steps; the depth bias; the viewport; the change to the rows) is `shadow_zoom`, tested on the host, including that the zoomed viewport draws each point where the changed lookup reads it With `shadow_darkness_percent` above 0, each draw into the map whose vertex shader takes a character's input (bone indices without a second texture coordinate: `shader_scan`, marked as the game makes it) and that binds 16 or more rows of its bone palette (cb2: rigid pieces such as shoulder pads bind 16, a few bones; props near the player come along) and is one of the draws near the player is drawn again in `after_draw` (`wsmod_d3d11_redraw`) into a 4096x4096 depth map of ours. Which are near (`near_characters`): every 500 ms, each character's draw copies its vertex shader's cb0 rows 0-3 (its matrix to the map's clip space) and cb2 rows 2-4 (its first bone, whose translation is where it stands) as it is made, since the game refills those buffers during the pass; once they are back, the inverse of the lighting's rows 11-13 takes each to view space, the player is the nearest body (128 or more rows bound) within 1.5 m to either side of the screen's middle and 3 m above or below it, and the draws within 6 m of it are remembered by their index and vertex buffers and the call's counts, with which of the pass's draws with the same ones each was; each frame a character's draw that matches one is redrawn; when a pass misses one of them (the game changed the player's detail level, as when a wall pushes the camera in), the places are read again after 100 ms rather than 500, at most once between the regular reads (a draw the game makes only some frames must not keep it reading). Each copy steps outside DXVK's render pass, so cb0 is copied only when its binding changes (one or two a pass). Each redraw binds our map and then the game's again, which in DXVK ends and begins a render pass, so redrawing every character (~475 draws a frame) made the shadow pass half again as long. A redraw has its targets set without the hook (`wsmod_d3d11_set_targets`, so no listener takes it for the game's) and the bound viewport moved so a window of the map, 4096 of its texels across around the player (placed each pass in whole texels; about 54 m at 1.3 cm a texel with a 16384 map), falls on it, so it holds those characters alone through the map's own view at the map's own sharpness; it is cleared when the map is next bound after the lighting read it, and `filter_ps` reads it at t11 through that window (8 taps, its own 8-tap search for how far the character casting the shadow is, so a canopy's height does not blur it; a little bias), its shadow taking `shadow_darkness_percent` of the sky light like the rest (the darker of the two wins). With `debug_log_cost` the character map is left out every other 10-second window (each cost line says which), and the CPU time of telling characters' draws apart and drawing them again is counted with the performance counter. | its settings, `options`; which shaders read a shadow map, and which vertex shaders are characters', `shader_scan`; the zoom, `shadow_zoom`; which characters are near the player, `near_characters`; the blob shadow's texture, `blob_shadow` |
| `terrain_fine_detail` | on by default. Fine grain on the ground up close: listens to `d3d11_hooks`. When the game makes a pixel shader whose signature is LandPS's (inputs SV_Position, TEXCOORD0.xyz, TEXCOORD1.xy, TEXCOORD2.xyzw in registers 0-3, four outputs; no other game shader has it), `land_patch` rewrites its bytecode and the patched shader is made with `wsmod_d3d11_create_pixel_shader` and kept on the game's as private data (`SetPrivateDataInterface`), so it lives as long as the game's; `before_draw` looks it up for the bound shader (the last answer cached) and draws with it. The patch: before each layer read (colour t0-3, normal map t4-7) it works out from the coordinates' screen derivatives how many texels a pixel spans, a fade from that, and the coordinates of a second read 8.54 times finer, turned by the integer matrix (8 -3; 3 8) (each terrain chunk has its own offset in the layers' coordinates and neighbours differ by whole tiles: an integer matrix keeps whole tiles whole, so the grain meets at chunk edges); after the read, inside a branch taken only where the fade is above 0, two `sample_d` reads with equal gradients in both directions (trilinear, not the sampler's 16x anisotropy), the fine one's gradient at least a texel so the grain does not vanish where the ground is most magnified, the second three mips blurrier, and their difference times the fade added to the colour's rgb or the normal's y and w (its x is the height the layers blend by, left alone). A layer's colour and normal reads share one setup. Four temporaries are added, the container is rebuilt with its chunk offsets fixed and its checksum written (`utils/dxbc`). Every one of the 1537 LandPS variants in the game's shader file was patched (1530; seven have no layer reads) and made by D3D11 under Wine. With `debug_log_cost`, terrain draws switch between the patched and the game's shader every 20000 draws, and each run of terrain draws is timed with GPU timestamps. `frame_probe` hooks the same functions itself, so the two cannot be on together | its settings, `options` (the debug switches only); the bytecode patch, `land_patch` |

### Settings

All settings live in one file, `wsmod/settings.ini`, with a `[section]` per feature named after it, in five groups
that each start with a banner: SERVER, GRAPHICS, PERFORMANCE, FIXES and DIAGNOSTICS. Each registry hands `startup.c` its groups
(`features/registry.c` the server, fixes and diagnostics groups, `performance/registry.c` the performance one, `graphics/registry.c` the graphics one), and
`startup.c` puts them in that order for `wsmod_settings_load`. The core owns
the file: `core/settings` creates it on first start from each feature's `default_settings` text, parses it with
`utils/ini`, and hands each feature its own section (`WSModIniSection`) when it runs. Every feature gets
`enabled = yes|no` for free: `startup.c` reads it, so a feature never implements its own off switch. Whether a
feature is on when the file does not say is its `enabled_by_default`: on for a change most users want (the custom
server, `url_mapper`, `ssao`, `shadows`, `terrain_fine_detail`, `job_workers`), off for what is experimental (`parallel_draws`) or a workaround or diagnostic that only some need (`winhttp_timeout`, `stack_dump`, `event_tracer`, `sender_tracer`, `packet_probe`, `packet_log`, `message_injector`, `frame_probe`). The rules:

- The file is never overwritten. A feature missing from it keeps its defaults, including on or off.
- A syntax error rejects the whole file. Each feature is then handed an unusable section
  (`wsmod_ini_section_usable` is false) and normally carries on with its defaults; a feature for which that would
  be unsafe, like `custom_server`, checks it and does nothing.
- A bad value is that feature's own business: it validates its keys and refuses what is wrong (again
  doing nothing is the safe choice), and logs the line number.
- Unknown keys and sections are warned about by the core, using each feature's declared `keys`, to catch typos.

### Adding a feature

A feature that changes how the game renders goes in `src/graphics/` instead of `src/features/`; read that folder for
the other in each step below.

1. Make `src/features/<name>/<name>.c` and `.h`. Define one `const WSModFeature wsmod_<name>_feature` with the
   feature's `name`, whether it is `enabled_by_default`, a `description` (a comment written above its
   `[section]` line) and the `default_settings` text of its section (every key shown with its default value, none
   commented out; the core writes the `enabled = yes|no` first line itself), its
   `keys` (or nullptr) and an `apply` function. `apply` must log what it did and never fail the caller.
2. If it has settings, put them in `src/features/<name>/options.h` and `options.c`, pure C like every feature's:
   `WSMOD_<NAME>_DESCRIPTION`, `WSMOD_<NAME>_DEFAULT_SETTINGS` and `WSMOD_<NAME>_KEYS` for the feature definition,
   the defaults and ranges as `WSMOD_<NAME>_DEFAULT_*`, `_MIN_*` and `_MAX_*` macros that the text is built from
   with `WSMOD_INI_TEXT` (so the text cannot show a value the code does not use), a `WSMod<Name>Options` struct, and
   `wsmod_<name>_options_read`, which starts from the defaults and returns false with a message naming the line.
   `apply` calls it and logs `[<name>] rejected, nothing changed (...)` on false. Add
   `tests/features/<name>/test_options.c`, which calls `check_options` (`tests/support/options_check.h`): it checks
   that every key is shown in the text and that the text reads back as the defaults.
3. Add the `.c` files to `feature_sources` (or `graphics_sources`) in `meson.build`, and the tests (`test_options.c`, and any for its other
   host-testable modules) to `host_tests` in `tests/meson.build`, each with the modules it links.
4. Include the header in `src/features/registry.c` and add `&wsmod_<name>_feature` to `FEATURES`, the order features
   run in, and to one of its settings groups (`SERVER`, `FIXES` or `DIAGNOSTICS`), the order of the sections in a new
   settings.ini under that group's banner. For a graphics feature, `src/graphics/registry.c`'s `FEATURES` and
   `SETTINGS_ORDER`. A `static_assert` in each checks that the groups hold every feature.

Nothing in `core`, `platform` or `proxy` changes. If a feature needs something the platform does not offer yet (a new
kind of hook, a new fact about the process), add that to the platform as a plain tool, not as feature logic.

## Rules the code follows

- Addresses are RVAs; never absolute.
- A patch is applied only if the current bytes equal `expect` (wildcards allowed). Otherwise it is
  skipped and the actual bytes are logged. Wrong build means no change.
- A manifest with any error is rejected whole; a half-applied patch set is worse than none.
- Every failure is logged and leaves the game running unmodified.
- The `WSModApi` table has static lifetime: mods keep the pointer.
- MinHook is only named in `hook.c`.

## Testing

- `tests/` mirrors `src/`: the host tests of `src/<path>/<module>.c` are in `tests/<path>/test_<module>.c`, each a
  program of its own built with ASan and UBSan and linked with only `src/utils/` and the modules it tests (`meson test
  -C buildDir --suite host`, or one by name, such as `ssao/rounds`). They cover `byte_pattern`, `text`, `ini`,
  `cmdline`, `dxbc` (utils) and `manifest` (core); the `args_fixer` rule `strip_program_name`; every feature's `options` (each
  key shown in its default text, the text reading back as the defaults, and each feature's ranges and bad values,
  with the shared checks in `tests/support/options_check.c`); `cmdline_supply` (`custom_server`); `event_format`
  (`event_tracer`); `message_patch` (`message_injector`); `number_list` and `packed_world` (`packet_log`);
  `object_ids` and `frame_record` (`frame_probe`); `lighting_shaders` and `rounds` (`ssao`, `rounds` with the draw
  sequences seen in the game: the FillPS draws a round opens with, bare or with the water's textures left bound, the
  portraits lit on the scene's targets, half-pixel viewports, the water's own depth, split rounds); and
  `shader_scan`, `shadow_zoom`, `blob_shadow` and `near_characters` (`shadows`); `land_patch` (`terrain_fine_detail`,
  on a small shader with the game's signature compiled from `land_fixture.hlsl`); including malformed input and
  argument-injection attempts. `tests/support/check.h` has `CHECK`.
- `tests/wine/run_wine_test.sh`: builds `probe.exe` and checks, from the program's output and the log, that
  the proxy loads, the entry hook fires, a patch applies, a wrong-bytes patch is refused, and a mod's
  hook runs and passes the call through; and settings.ini: it is created with every feature's
  defaults on first start, an edited file is used and kept, the uniform `enabled` switches a feature off, typos are
  warned about, a bad value or a broken file stops only the custom server's supplying;
  and the Custom Server setting: normal command-line arguments (`/auth host ...`) work with or without the file.

## Not done yet

Graphics hooks (the game loads d3d9/d3d11/dxgi by full system path, so they cannot be proxied from
the game folder; hook the stored function pointers instead), hook-by-manifest, a `wsmod.ini` for
settings, and any real game fix.
