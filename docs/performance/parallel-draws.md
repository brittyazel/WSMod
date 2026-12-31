# How `parallel_draws` works

The game sends every draw to the graphics card from its main thread, and in busy places that thread is what limits the
frame rate. `parallel_draws` has several threads record the draws of the terrain, of the scene's models and buildings,
of what is see-through, and of the shadow map into Direct3D 11 command lists, which the main thread then plays back.

It is on by default. `wsmod\parallel_draws_off` turns it off while the game runs. Ideas that were measured and dropped
are in [tried-and-dropped.md](../research/tried-and-dropped.md).

## What the game does

- It reaches its renderer (`C_140b61270` at `PTR_140c65670`, a wrapper around Direct3D 11) only through the object's 95
  methods: 2,108 calls, and no code outside it touches a field. The renderer keeps what it has bound in the object,
  and binds a change only at the next draw.
- The terrain loop `FUN_1403613f0` sets the terrain's state up and calls the tile draw `FUN_140383920` for each tile
  in view.
- Models, buildings and much else go through a render queue. Its runner `FUN_1407c2170` sorts a pass, groups items
  next to each other with the same handler into batches, and calls the handler's draw for each. A draw is told the
  batch before it, to skip what that has set.

## A fork

1. **Noting.** While the game's own loop or runner runs, each draw is only noted, with its arguments (`terrain`,
   `batches`).
2. **Sharing out.** The calls are cut by weight (`work_plan`): a model batch costs about as much as 6 items besides
   its own, a building or an effect 13. Too few are drawn on the main thread as ever.
3. **Recording.** The main thread and the others each draw through their own copy of the renderer, onto their own
   deferred context (`recorders`).
4. **Playing back.** The main thread plays the lists back in order and keeps its own state.

There are two ways to share out:

| | Used for | How |
|---|---|---|
| ordered pieces | the terrain, the scene, what is see-through | about three pieces a thread, each a command list of its own, taken by whichever thread is free and played back in order |
| any order | the shadow map (only depth, the nearest wins) | small runs, taken by each thread into its one list |

A thread that has to share its core with another takes less, and does not hold the main thread up.

**Where the driver does not record command lists** (AMD's own on Windows), playing one back costs the main thread what
recording it did. There the main thread records nothing: it plays each ordered piece back as soon as another thread
has recorded it. (Not in a small pass, which has too few pieces for that: there it records its share, then plays all
of them back.) `wsmod\parallel_draws_other_playback` makes it go the other way while it is there, to compare, and to
try that path where the driver does record them (DXVK).

## Which draws are recorded

- **The terrain**, once a frame, if there are 32 tiles or more. While the scene's callback for tiles is set (code this
  does not know) the main thread draws them.
- **Pass 0 of the main scene** (the runner's call returning to `0x360368`), in its order: each run of batches that can
  be recorded is a fork, and the others are drawn between them.
- **Pass 0 of the shadow map** (returning to `0x361395`), in any order. It is not sorted: that saves the main thread
  about 1.1 ms a frame in a city, for 0.4 ms more recording. `shadows` has its scenery map drawn the same way.

- **Pass 5 of the main scene** (returning to `0x360b6f`), in its order: what is see-through, after the lighting. In a
  city that is about 210 models (glows, signs, glass) and 840 effects a frame, of which some 610 have no particles.

Of those passes `recordable` picks the models (`FUN_1403283c0`), the effects (`FUN_14032c620`), and the buildings
(`FUN_1402d2ba0`), except:

- a model batch that draws into targets of its own (`offscreen`): it links the renderer's lists of targets, which a
  copy shares with the game's, and the game crashed later;
- a building whose file is still loading (`building`): its draw would finish the load, which two threads must not do
  at once;
- an effect of a kind that is not known, that asks the world for the height of the ground, or whose points do not
  fit a copy's room for them (`effect`);
- all of them until their draws have set their static data up, which the game's compiler made for one thread.

The queue's items have seven handlers in all. Six are known here; the seventh draws a box around a building, only ever in
pass 3, which is not recorded. A listener of `d3d11/hooks` can ask for the draws
on the immediate context (`frame_probe` does while it captures).

## A copy of the renderer

`router` swaps the renderer's table of methods for one of thunks. Each looks in a thread-local slot: a thread that has
set a copy there has its calls go to the copy, and every other thread's go to the game's renderer as before.

`renderer_copy` makes a copy byte for byte at each command list, and `d3d11/full_state` gives the deferred context what
the immediate one has bound, so what the copy believes is bound is. `renderer_copy.h` says what becomes of each part.
Some were learned the hard way:

- **The running counts** of what was drawn are carried back to the game's renderer, for every topology. A later pass
  reads them, and without them the scene's models came out black.
- **The factories** (methods 4 to 25) always run on the game's renderer. What they make remembers its renderer and
  queues its loads there: made on a copy, a texture's first use waited for ever.
- **Points and indices** that a draw writes itself (an effect's) go into two buffers of the copy's own, written from
  their start in each list. The game's own functions do the writing: at the start they map with `DISCARD`, as a
  deferred context wants.
- **Constants** go into buffers of the copy's own (`ring_plan`), 16 MB a list at the most. Running out is logged.

## What the threads share

The game draws on one thread, so what its draws reach is not made for several. While threads record:

- **Things made on first use** (a texture's views and sampler, shaders, input layouts) are made under one lock, taken
  only when there is something to make (`game_locks`). A texture's list of views gets its full length at once, so that
  it never moves under a reader (`view_array`).
- **A load that is not finished** is left to the main thread, which finishes it after the recording; the draw goes on
  without it, as the game's would (`left_loads`). Waiting for it on a recording thread froze the game: the load can
  need the main thread.
- **A shader still loading** cannot be gone without. The main thread waits for it, while it waits for the others.
- **A particle emitter's table**, which the game makes at its first draw with memory and random numbers of its own, is
  made just before the recording on the main thread, by the game's function (`effect_tables`).
- **Ribbons** sort their pieces in two arrays that all of them share: they are drawn one at a time. One takes a few
  microseconds, so a thread first waits for its turn with pauses only: going to sleep at once made each wait many times
  longer. The main thread does the work handed over to it while it waits, as the thread drawing a ribbon may be waiting
  for that.
- **The maps of Direct3D states** are read under a shared lock when a look beforehand finds all that a draw wants
  (`state_lookup`), else under an exclusive one (`state_maps`).

## When it gives up

It leaves the draws to the game for good, and says why in the log, when the device cannot bind constants at offsets or
map them as the copies do, when a command list cannot be finished, or when the game makes a new device (`readiness`).

## What it saved

Measured in the city with Wine and DXVK, as each part was made:

| | |
|---|---|
| all of it, at a 600 m view distance | about 2 ms of the main thread a frame, 84 to 97 frames a second |
| the buildings | 71.9 to 74.1 |
| what is see-through (Thayd's crowd, 2026-12-29, measured twice) | 101.9 to 107.6 and 101.5 to 105.8: 0.4 to 0.5 ms of the 1.07 it took |

`debug_log_cost` in `diagnostics.ini` logs what the forks take, each thread's share, the waiting at the locks, and the
loads left to the main thread. `debug_log_passes` logs the render queue's passes, and where the time of the
recorded ones goes.

## Files

| File | What it does |
|---|---|
| `terrain`, `render_queue` | the two places draws are taken from, and what is done with them |
| `batches` | noting and drawing the render queue's batches |
| `recordable`, `offscreen`, `building`, `effect` | which of them can be recorded |
| `effect_tables` | the tables of the particle emitters, made beforehand |
| `fork` | whether draws are worth recording, and one fork of them |
| `recorders`, `work_plan` | how a fork runs, and how its calls are cut |
| `renderer_copy`, `ring_plan`, `router` | the copies, their constants, and how calls reach them |
| `game_renderer`, `readiness` | the game's renderer and its lock; when recording can go on, and the off switch |
| `game_locks`, `view_array`, `left_loads` | what is made or loaded on first use |
| `state_maps`, `state_lookup` | the maps of states |
| `record_cost`, `lock_cost`, `pass_census`, `pass_pieces` | the measuring |
| `options` | the settings |

`game/renderer_layout`, `game/pass_run`, `d3d11/full_state`, `d3d11/hooks`, and `worker_pool` in `src/platform/` are
what it stands on.

| Off switch (an empty file in the game folder) | What goes back to the main thread |
|---|---|
| `wsmod\parallel_draws_off` | everything |
| `wsmod\parallel_buildings_off` | the buildings |
| `wsmod\parallel_see_through_off` | what is see-through |

## Tests

`building`, `effect`, `left_loads`, `lock_cost`, `offscreen`, `options`, `ring_plan`, `state_lookup`, `view_array`, and
`work_plan` have host tests, and `tests/wine/router` calls through the thunks. The forks themselves have no test outside the game.
