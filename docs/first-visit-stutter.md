# The first-visit frame drop: texture streaming and the job system's lock

Findings from 2026-12-19, WildStar client build 16042 under Wine (Bottles, DXVK), Ryzen 5800X3D, RX 7900 XT, with WSMod's
`job_workers` (8 workers, one per core), `parallel_draws`, `parallel_poses` (now `pose_cull`) and `occlusion_cull` on.

Addresses are RVAs: the address minus `0x140000000`. `FUN_14xxxxxxx` names are the decompiler's, so they are full addresses.
A claim is **measured** when a probe in the running game showed it, and **read** when it comes from the decompiled code or
the disassembly only.

## The symptom

The first time in a session that the player runs into a busy area (the centre square of the city was the test), the frame
rate falls from 50-65 to about 35-38. Running the same loop again, or leaving and coming back, stays above 50. It happens on
native Windows 11 too, so it is not Wine- or DXVK-specific, though Wine makes one part of it more expensive (see "Why
Wine makes it worse").

The unrelated one-second full freezes are something else: the client writes an error dump for the server message
`0x0638` (ServerEntityCommand, "Invalid or foreign Message Id #1592"). That is a server-side bug.

## Summary

1. Running into a new area makes the game **start** many texture loads on the main thread: up to about 1,400 a second.
   Each start costs the main thread about 140 µs (**measured**), roughly 4-5 ms a frame at 40 FPS. A second visit finds
   the textures loaded, so it costs nothing.
2. About two thirds of that time is the main thread **waiting for the job system's global lock**. Starting a load
   schedules a header read and a job, and both take that lock (**measured**).
3. The lock is busy because the worker that finishes each job **wakes the job's waiters (`SetEvent`) while it still
   holds the lock** (`FUN_1401c6280`). That is about 5,000 wake-ups a second when calm and 12,000 in the burst, each about
   20 µs under Wine. They make up 60-95% of the time the lock is held (**measured**).
4. That wake-up cannot simply be moved after the unlock. Jobs are reused (wait, reset the event, restart), and a late
   wake-up lands on the next run. Two attempts at that hung the game (see "What was tried").

The main thread never waits for a texture to finish loading. Its cost is starting loads, and the lock it meets there.

**Status (2026-12-19): not solved.** Moving the load starts off the main thread and taking the render queue's sort off
the job system both work as designed, but neither raised the first-visit low (see "Results and what is left").
`job_signals` (skipping the done signals nobody waits for) raised the low from 36-38 to about 40 in one run;
`texture_jobs` (the texture loader's jobs kept off the job lock, `docs/texture-jobs-design.md`) to about 46.

## How the game streams textures

### Texture handles (`C_140b616b0`)

What a model or material holds for each texture. Fields (**read**):

| Offset | What |
|---|---|
| `+0x08` | the texture object |
| `+0x14` / `+0x18` / `+0x1c` | floor, bias, scale: what the detail level is worked out from |
| `+0x20` | the level it wants (0 = sharpest) |
| `+0x24` | flags: bit 0 set up, bit 1 ready |

- Slot 4 `FUN_1402890b0(handle, budget)`: the set-up. The first time, it checks the header is in (`FUN_140288b50`),
  works out the level (`FUN_1402887a0`), takes a reference on that level (`FUN_140288840`), which starts the load, and
  sets bit 0. Then it polls for the load with the budget and sets bit 1 when it is done. `parallel_draws` hooks this
  function, so a probe has to swap the vtable entry (`0xb616b0` + 4 × 8) instead.
- Slot 6 `FUN_140289190(handle, floor, bias, scale)`: a new wanted level, called about 16,000-33,000 times a second.
  When the level changes, it references the new one and unreferences the old.
- Slot 7 `FUN_1402891f0`: the texture getter. The first time, it calls the set-up with budget −1 (no limit). In the test
  run that happened once (**measured**), so it is not where the time goes.
- `FUN_1402887a0`: level = clamp(log2(size × scale) + bias, floor, levels − 1).

### Texture objects

Fields (**read**): `+0x10` the renderer, `+0x38` the header loader, `+0x40` the kind (0 = 2D, 1 = cube, 2 = volume),
`+0x44` the size, `+0x4c` the number of levels, `+0x50` a reference count for each level, `+0x58` the sharpest level held
or loading, `+0x5c` the level loaded, `+0x60` the load in flight, `+0x68` the current texture.

- `FUN_140288840(texture, level)`: adds a reference to the level. If it is sharper than `+0x58`, it calls the renderer's
  slot 10, 12 or 14 (2D, cube, volume) to start a load, replacing the one at `+0x60`.
- `FUN_140288980`: removes a reference. It is cheap (**measured**).
- `FUN_140288d50`: polls the load in flight with a budget. When it has finished, it makes that load the current
  texture.

### Who makes the handles, and when

- **Models** (`C_140b63970`, constructor `FUN_1402f22e0`, made by `C_140b64180` slots 4 and 5). Slot 3,
  `FUN_1402f5750`, is a staged prepare. Its flags are at `+0x34` (`0x1f` or `0x3f` when done). The stages are: the
  file; the buffers; the texture handles (made with `FUN_1402ec8c0`, detail from `+0x428`/`+0x42c`/`+0x430` × the
  asset's factor); then each handle's set-up with the budget. It returns 0 for "not yet" and carries on at the next
  call. The handles are at `model+0x420` + i × 0x18 + 0x10. Their count is at `asset+0x1c0`, the factors at
  `asset+0x1c8` + i × 0x20 + 8.
  - It runs only on the main thread, about 200,000 calls a second, almost always with budget 0, which means no waiting
    (**measured**).
  - Models are made just before they are first drawn: about 75% are first prepared within 0.1 s of being made
    (**measured**).
  - 97% of new models are ready at their first prepare, because their textures are already in memory. The rest are
    simply not drawn for a frame or two (**measured**).
- **Materials** (`FUN_1401e5510`, layers in a list at `+0x4e8`, up to four textures each). These are where most of the
  main thread's cost while running comes from. Each texture's first use costs about 0.1 ms with budget 0 (**measured**).
- 81% of handles get their first set-up within 0.1 s of being made, and none waits longer than 5 s (**measured**).
  Loading "when the handle is made" would gain nothing.

### The renderers: a D3D9 design under D3D11

The exe still has three renderer classes with one interface (**read**):

| Class | What | Texture load starts (slots 10 / 12 / 14) |
|---|---|---|
| `C_140b60e70` | D3D9 (near `FUN_1402698c0`: `d3d9.dll`, `Direct3DCreate9Ex`) | `FUN_14026dc70` / `26e080` / `26e540` |
| `C_140b61270` | D3D11, the one in use (near `FUN_140276670`: `D3D11CreateDevice`) | `FUN_14027b3a0` / `27b7b0` / `27bc70` |
| `C_140b60a80` | a stub: every texture slot is `FUN_1407db510` | |

The D3D11 load start is nearly line for line the D3D9 one. The texture interface follows D3D9's rules: make a texture,
then fill it later, and do all of that on the thread that renders. D3D11 allows creating textures on any thread, but this
design never takes advantage of it. The image loader still handles `.tex/.tga/.dds/.png/.bmp/.jpg`, the D3DX-era set.
The device is at `renderer+0x18c0`: it is passed to `NvAPI_D3D_GetCurrentSLIState`, and slot `0x28` is
`CreateTexture2D`.

### Starting a load: the steps and what each costs

For the D3D11 renderer and a named texture (nearly all of them), all on the main thread:

1. `FUN_14027b3a0` (slot 10) takes the renderer's spin lock at `+0x18`, looks up the file (`FUN_1401b5110`), and looks
   for the load in a hash table at `+0x1b20`. If it is not there, it makes a load object `C_140b61d40`
   (`FUN_1402a0110`) and starts it (`FUN_1402a0680`).
2. `FUN_1402a0680` calls `FUN_1402a0970(load, 2)`. Since the load has a name (`+0x48`), that takes the named branch:
   `FUN_140279ed0`. That makes a loader `C_140b62010` (`FUN_1402ae670`) and calls `FUN_1402aebb0`, which picks the
   format by extension.
   - For `.tex`: it opens the archive file (`FUN_1401b5b50(DAT_140c63788, name, 1, 3)`, cheap: 2-14 ms a second, **measured**).
   - Then, through `FUN_14029cec0`, `FUN_1402aee80` makes a 0x70-byte buffer and asks the stream (slot `0x58`) for an
     asynchronous read of the header. It also schedules a job, `FUN_14019dca0` (type `0xc`, priority 2), that runs
     `FUN_1402af030` once the header is in. **This step is the main thread's whole cost** (**measured**). The header read
     and the job scheduling both take the job system's lock.
   - Only a load without a name creates an empty `CreateTexture2D` here (the device's slot `0x28`, `renderer+0x18c0`).
3. Then it sends a file request (`FUN_1401b6bf0`, cheap) and adds the load to the renderer's list.

After that, all on worker threads (**measured**: these never ran on the main thread):

- `FUN_1402af030`: checks the header (magic `XFG`, version 3). It asks for the data with `FUN_140279d70` and the callback
  `FUN_1402af660`, which makes the D3D textures. Then it schedules `FUN_1402affc0`.
- `FUN_1402affc0`: the decode, up to 2 s of work a second across the workers in the burst. LZMA (`FUN_1401d5110`) runs
  on the asset threads, and a JPEG-style Huffman decode (`FUN_1402c0490`, `FUN_1402c0070`, ...) on the workers.
- The upload happens on the main thread later, in the load's readiness check: `FUN_1402a1960`, then `FUN_1402a0ca0`.
  `parallel_draws` hooks the readiness check, in its list of resolves.

## The job system

One global object, `PTR_140c63758` (**read**):

| Offset | What |
|---|---|
| `+0x08` | the lock's owner (a thread id) |
| `+0x10` | the lock count (it is recursive) |
| `+0x18` | the number of threads waiting |
| `+0x20` | the event they wait on |

The lock is taken by inlined loops, about 213 of them: up to 1,024 `lock cmpxchg` tries, then `FUN_14019fb60`, which
counts itself a waiter and sleeps on the event. Releasing clears the owner and the count, then calls `SetEvent` if
anyone is waiting. The game's other locks have the same shape with the count at `+8`, for example the allocator's at
`DAT_140c67400`.

Jobs (base `C_140b5f830`, constructor `FUN_1401c5c80`; the usual kind is `C_140b5f780`, made by `FUN_1401c75d0`). Fields
(**read**):

| Offset | What |
|---|---|
| `+0x08` | reference count |
| `+0x20` | the done event: always a `C_140b5e790`, made by `FUN_1401a1070`, manual reset |
| `+0x28` | state, 4 = done |
| `+0x34` | flags |
| `+0x40` / `+0x48` | the work's context and function |
| `+0x60` | another event-like object |

Slot 1 is `FUN_1401c63e0`, a plain release (it destroys the job at zero).

The event class `C_140b5e790` (**read**):

| Slot | Function | What it does |
|---|---|---|
| 0 | `FUN_140001e50` | add a reference |
| 1 | `FUN_14019ff10` | release, calling `CloseHandle` at zero |
| 2 | `FUN_1401a0020` | `SetEvent(this+0x10)` |
| 3 | | `ResetEvent` |

The job functions:

- `FUN_14019dca0`: makes a job (`FUN_14018b280`, then `FUN_1401c75d0`) and submits it with slot 11, `FUN_1401c6f60`,
  which takes the lock. If the job has nothing left to wait for, `FUN_1401c60b0` runs its work **on the thread that
  submitted it**, inline. Texture callbacks were never seen to run inline on the main thread, though (**measured**).
- The worker loop, `FUN_14019e200` (thread start `FUN_14019f950`, the start of every game thread), calls
  `FUN_1401c6280` with the lock held at `0x19e407`. It is the only caller. That function runs the job's work with the lock
  released, takes the lock again, sets state 4, and **signals the done event at `0x1c6374` while holding the lock**.
  Then it releases `job+0x60` (`0x1c6383`, which can call `CloseHandle`), frees its lists through the allocator, and
  tail-calls the job's release. The worker loop releases the job lock right after (`0x19e40c`-`0x19e46d`), then calls the
  job's release again at `0x19e473`.
- `FUN_1401c5ea0`: the job's destructor. It takes the lock, frees lists, and releases `+0x20`.
- `FUN_1401c73a0`: waits for a job, then **resets it for reuse**: it calls the event's `ResetEvent` and sets state 0. The
  per-frame object-update levels run on such reused jobs, as does `job_workers`' level dispatch.
- `FUN_1401c6420`: waits with a budget. A budget of 0 answers "not done" at once, with no waiting and no helping.

The allocator: `FUN_14018b280` allocates and `FUN_14018b900` frees, under `DAT_140c67400`. Large blocks are freed by
`FUN_14018b710` and `FUN_14018b570`, which call `VirtualFree` (decommit or release) **while holding the allocator's
lock** (**read**, and **measured** up to about 110 ms a second).

## Measurements

From the probe runs on 2026-12-19, each a fresh session running into the centre square (**measured**):

| | Calm | Running into the square |
|---|---|---|
| Main thread, starting texture loads | 10-20 ms/s | 100-250 ms/s |
| Load starts | 50-150 /s | up to about 1,400 /s (about 140 µs each) |
| Main thread asleep on a lock | 15-40 ms/s | 125-185 ms/s (90% of it on the job lock) |
| Job lock held | about 9% of the time | up to 44% |
| `SetEvent` while holding the job lock | about 5,000 /s, about 86 ms/s | up to 12,300 /s, 264 ms/s |
| `CloseHandle` / `VirtualFree` while holding the job lock | under 10 ms/s each | up to 62 / 56 ms/s |
| Other threads asleep on locks | about 50-150 ms/s | 400-600 ms/s |
| Main thread, `FUN_14019dca0` for all its jobs | 80-100 ms/s (about 3,000 jobs a second) | more |

98% of the `SetEvent` calls under the job lock come from `FUN_1401c6280` at `0x1c637a` (the return address), each on a
different job's event.

### Why Wine makes it worse

A `SetEvent` that wakes a thread costs about 17-21 µs here (**measured**), against a few µs on Windows. The lock is held
across that call, so under Wine the queue behind it grows roughly in proportion. Windows has the same pattern, just
cheaper. That fits the drop being smaller but still there on a native PC.

## What was tried

| Attempt | Result |
|---|---|
| `texture_budget`: limit sharper-level requests (handle slot 6) to N a second | No change. It rarely engaged: about 90% of the loads come from a handle's first set-up, not from slot 6. Removed. |
| Prefetch: start loads when a handle or model is made | Not built. Handles and models are made just before use, so there is no lead time to use. |
| Spin up to 50 µs before the game's lock sleeps (`FUN_14019fb60`) | No change: the time just moved from sleeping to spinning. The lock is really held. |
| Read-before-CAS spin loops (2026-12-17, `job_workers` work) | No change, for the same reason. |
| Signal after unlock, v1: swap each job's work pointer (`+0x48`) for a wrapper | **Hung the game at once.** Some jobs run on several workers together, and the others called the wrapper without its thread-local state. The off switch did not cover the swap. |
| Signal after unlock, v3: patch the two calls at `0x1c6374` and `0x1c6383` and the call at `0x19e473`; no game objects written | **Hung the game within seconds.** A reused job's waiter sees state 4, resets the event and restarts the job before the late `SetEvent`, which then marks the new run as done. In the seconds before the hang, the job lock was held 0.4-0.8% of the time instead of about 9%, which confirms the cause. |

Do not retry the last two: setting the state to done and signalling the event must stay together under the lock. Moving
the signal out would mean moving the state change out too, which changes the completion protocol the whole game relies
on.

## Who uses the job lock: the job census

A read-only count of completed jobs by what they run (2026-12-19, `texture_loads` on, paced; **measured**):

| Job | Loading into the world (5 s) | In the world (48 s) | Scheduled by |
|---|---|---|---|
| `FUN_140370c60`: sort one chunk of a linked list (`FUN_140370b30`) | 647 /s | **1,619 /s** | main thread |
| `FUN_140370e20`: merge two sorted lists (`FUN_140370d30`) | 526 /s | **1,317 /s** | main thread |
| texture pipeline: `FUN_1402af030`, `FUN_1402affc0`, object jobs `C_140b5ff20` and `C_140b61fd8` (stream reads) | **about 8,250 /s** | about 950 /s | other threads |
| about ten other per-frame jobs (`FUN_14035a150`, `FUN_14035ac20`, `FUN_14035b0e0`, `FUN_140310e70`, ...) | | about 100 /s each | |
| all jobs | 10,668 /s | 5,108 /s | |

The two list-sort jobs are a parallel merge sort over linked lists that three of the game's sorts use: the render
queue's (`FUN_1407c2470`, which cuts each pass's list into chunks sorted as jobs and merges them pairwise in a tree of
jobs built by `FUN_140370c80`), and two sorts of the scene's lists (`FUN_140370f00`, list link at `+0x70`, and
`FUN_140371550`, link `+0x588`, called from `FUN_140359e70` and `FUN_140362750` with the comparisons `FUN_14038aa00` and
`FUN_1403838d0`).
Together they are about 65 tiny jobs a frame, **58% of all the job system's traffic in the world, every frame, calm
or not**. Textures dominate only while the world loads. The A/B below split it: the render queue's sort is about 735
jobs a second (about 10 a frame), the two scene-list sorts about 2,800. Earlier work (2026-12-19) found the render
queue's sort's time is in the comparisons, not the jobs, and the game's one-thread path is about twice as slow.

## Results and what is left

- **Texture load starts off the main thread** (`texture_loads`, tried and dropped). It hooked the loader's start
  `FUN_1402aebb0` and its readiness check `FUN_1402b1ae0` (which would read a never-started loader as "ready"). It
  worked with no visual change: the main thread's load starts went from 148 to 5 µs each. But the lowest FPS stayed
  the same (36-37), because the lock was just as busy and the main thread met it at its own frame jobs instead.
  Pacing the helper (0.3 ms of starts, then 1 ms of sleep) brought the other threads' lock waits back to normal, still
  with no FPS change. Moving work between threads does not help while the lock is the limit; taking work off the job
  system does. Once `texture_jobs` took the loader's jobs off the lock, a main-thread start was about 35-60 µs with
  no lock waits in it, so the code came back as part of `texture_jobs` (`start_loads_off_main`, on by default there;
  without the pacing, which was only for the lock). One square run with it (`job_signals` and `texture_jobs`
  on): low 48.2 FPS, against about 46 without it, also one run; every start ran off the main thread, about 490 ms
  of them in the 10 s of loading in (**measured**, but within what one run each can tell apart). Taken out again on
  2026-12-27: see [tried-and-dropped.md](tried-and-dropped.md).
- **The render queue's sort without jobs**: first `queue_sort` inside `parallel_draws` (a stable merge sort over keys
  read once per item, the game's comparison asked only when two keys are equal, so the order is the game's), then,
  until 2026-12-20, in `parallel_sorts` on the shared hook `game/render_sort`. It sorted every list whose comparison is the game's
  `FUN_1407c23a0`; its order check found 0 of about 3.5 million neighbouring pairs out of the game's order. A/B of the
  main pass in the busy city spot (`parallel_draws` on, the off switch toggled every 30 s, five windows; **measured**):

  | | without the game's jobs | the game's job sort |
  |---|---|---|
  | FPS | about 72.7 | about 67.1 |
  | list-sort jobs a second | 2,789 | 3,524 |
  | main thread's lock waits | 11.9 ms/s | 18.2 ms/s |
  | other threads' lock waits | 5.0 ms/s | 14.6 ms/s |

  About +8% standing in a busy place, though on its own the sort is slightly slower than the game's (1.28 against
  1.15 ms): the gain is the ~735 jobs a second that no longer go through the lock. **It did not help the first-visit
  drop**: running into the square with it on, the lowest FPS was 38.2, within the 36-38 of the earlier runs. That
  fits: it removes about 6% of the lock's traffic during the burst.

  **Re-tested once the lock was quiet** (late 2026-12-19): an A/B of the render queue's sort alone (the switch
  `wsmod\queue_sort_off` of a test build, ten 30 s windows in the busy city spot, the scene lists still sorted by
  WSMod) was a tie, the game's job sort 1.7% ahead within the windows' ±6%. `parallel_sorts` was removed (e25b353),
  then brought back at the user's request. Then the whole feature (both sorts, switched together by `wsmod\parallel_sorts_off`, ten
  30 s windows in the same spot, frame rate from `parallel_draws`' main pass) measured 56.9 FPS on against 55.1 off
  (+1.8, +3.3%), every on window above both off windows beside it. Since the render queue's sort alone was a tie, the
  gain most likely comes from the scene-list sorts (not measured apart).
  **Removed 2026-12-20**: re-measured with a per-second frame log and a profile (four 30 s windows, ours and the
  game's in turn): the game's own sort 56.0 and 56.8 FPS against ours 55.7 and 55.5, and the main thread on the
  CPU 74.4% against 80.7% (`queue_sort` and the game's comparison it called took ~73 ms of each second of it).
  With the lock quiet, the game's sort spread over its workers costs the main thread less; `queue_sort` is gone,
  the scene's lists stay sorted by `parallel_sorts` (since 2026-12-25 by the game's own path for short lists, with
  no hooks and no off switch).
- **Who waits for the done signals** (probe, 2026-12-19; **measured**). One run, about a minute: the world load and
  about 45 s in the world. Of the done events' signals (all from `FUN_1401c6280`, all under the job lock), **80% had no
  thread waiting**: 231,000 against 57,000. Those cost **about 20 µs each** (85% took 10-50 µs), while a signal with a
  thread waiting cost about 2 µs, mostly under 2. So the signals nobody waits for are 50-110 ms of the lock's time a
  second in the world and up to 270 ms in the load burst; the others 6-23 ms. The likely reason (not proven): Wine looks
  a handle up in its server the first time a process uses it, and a job's event that nobody waited on has not been
  looked up yet, while a waiter's wait already did that. If so, native Windows gains little. The same probe found the
  texture upload `FUN_1402a0ca0` costs the main thread at most 0.5 ms a second (longest call 0.02 ms): not worth
  moving.
- **`job_signals`** (on by default since 0.2.0): a gate beside each job's done event (32 bits in the event object's padding
  at `+0x0c`: a flag, the number of threads waiting on the system's event, and whether that event was ever signalled).
  A signal sets the flag and calls `SetEvent` only when a thread waits; a wait registers before it reads the flag. The
  job is still marked done and signalled together under the lock, so this keeps the rule the two hangs broke; only
  what a signal costs changes. See `src/performance/job_signals/`. Square run (fresh session, 2026-12-19): no hang,
  nothing wrong on screen, about 78% of the done signals skipped (3,100-4,700 a second) and every wait on the system's
  event matched by a signal to it; the lowest FPS was about 40, against 36-38 in every earlier run. One run, so a
  likely gain of a few FPS, not a proven one; the dip is still there. What still keeps the lock busy: each job's event
  is made and closed (`CreateEventW`, `CloseHandle`: 3,300-5,000 a second), and the allocator frees pages under its
  lock. Next idea: make the system's event only when a thread first has to wait on it.
  Checked again once the lock was quiet (late 2026-12-19, `texture_jobs` on, `parallel_sorts` off): an A/B with the
  off switch `wsmod\job_signals_off` (every signal goes to the system's event again; the gates are kept), ten 30 s
  windows standing in the busy city spot, frame rate from `parallel_draws`' main pass: 54.0 FPS on against 51.4 off
  (+2.6, +5.1%), every on window above both off windows beside it. Kept.
- **The two scene-list sorts** (built 2026-12-19 in `parallel_sorts`' `scene_sort`; removed and brought back the same day: their comparisons are a few fields, so each list is sorted whole on the calling thread with the game's `FUN_140370b30`, no jobs). Standing in the busy city spot: ~280 sorts a second of 234 items on average (353 at most), 0.016 ms each on the thread that renders (~0.1 ms a frame); ~650,000 neighbouring pairs a window checked, 0 out of order, 0 broken links. With `parallel_sorts` on, the game made ~2,200 jobs a second against ~5,300 off (58% fewer). The on/off frame-rate A/B (five 30 s windows) leaned ~5% towards on but drifted as much as that within the run, so the scene sorts' own share is not measured; with `parallel_sorts` off the frame rate moved only marginally. The comparisons are in fact `FUN_14038aa00` and `FUN_1403838d0` (a few fields each), not `FUN_140354f50`. Before: About 2,800 list-sort jobs a second remain, from `FUN_140370f00` (list link at
  `+0x70`) and `FUN_140371550` (link `+0x588`), called from `FUN_140359e70` and `FUN_140362750`, with the comparison
  `FUN_140354f50`. Running the game's own chunk sorts and merges (`FUN_140370b30`, `FUN_140370d30`) on WSMod's
  fork-join threads would take those off the job system too, with the same order.
- The allocator freeing pages under its lock (`FUN_14018b710`) is a second, smaller lock problem.

## How the probes were made

These are lessons for later probes:

- When a function another feature already hooks is called through a vtable, swap the vtable entry and call the original
  pointer. That still goes through the other feature's hook. MinHook cannot hook the same function twice.
- Pausing a lock's owner with `SuspendThread` to see where it is did not work under Wine: by the time the thread is
  paused, the owner has let go in 95% of cases. A sampler thread that polls the owner field, plus timers on the system
  calls made while a lock is held, answered the question instead.
- To find where a probed call comes from, record its return address once per call site with a short
  `RtlCaptureStackBackTrace`. Then map the addresses to functions with the decompiled files' start addresses.
- An off switch has to cover every change a build makes. Code patches stay until the game restarts.
