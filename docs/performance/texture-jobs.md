# How `texture_jobs` works

Every texture the game loads goes through a chain of five small jobs on its job system. Each job takes the job system's
one lock several times, and every thread of the game waits in that queue. `texture_jobs` gives the texture loader jobs
of WSMod's own instead, which do without that lock. The loading itself is the game's code, run in the same order.

It is on by default. It checks the game's code first (build 16042) and does nothing if it is another. Why that lock
holds the frame rate back is in [first-visit-stutter.md](../research/first-visit-stutter.md); ideas that were measured and dropped
are in [tried-and-dropped.md](../research/tried-and-dropped.md).

Addresses are RVAs (address minus `0x140000000`); `FUN_14xxxxxxx` names are the decompiler's. What is said of the game
was read in its decompiled code, and measured only where that is said.

## A texture's load

| Step | Where it runs | What `texture_jobs` changes |
|---|---|---|
| The start: open the file, ask for its header | the thread that wants the texture, nearly always the main one | nothing |
| 1. Read the header | the game's file threads | the job |
| 2. The header job: check it, ask for the rest | threads of WSMod's | the job, and the thread |
| 3. Read the rest | the game's file threads | the job |
| 4. The decode job | threads of WSMod's | the job, and the thread |
| 5. Make the Direct3D texture | the renderer's loading thread | the job |

A texture that needs no decoding goes from 3 to 5. Files other than `.tex` have no header job, and their jobs stay the
game's.

## Light jobs

The game's texture code hardly looks into its jobs: it calls their methods. So a **light job** can stand in for one. It
is an object of WSMod's that has the game job's layout where the game reads a field directly, and methods of its own:

- **Add a reference, release** (slots 0 and 1). The last release frees it, with what it held.
- **State** (3), and the **result** of its work (5).
- **Wait** (4), within the caller's time budget. A thread that waits sleeps on the job's state (`WaitOnAddress`), so a
  job needs no event object of the system's.
- **Cancel** (13), as the game's (`FUN_1401c71f0`). A function job that still waits passes it on to the job it depends
  on. An object job that has not begun ends as canceled; for one that has, its read or making is told.
- Any other slot is one the game was not seen to call. It does nothing, and logs `UNEXPECTED` with the caller, once.

Its state is kept with atomics, and with a flag of its own that is held for a few instructions. It never touches the
game's lock, queues, or lists.

One thing had to be added: the game starts a job's work and cancels it under its lock, so a cancel never meets work that
is still being started. Without the lock it could. A light job marks its work as starting, and a cancel that comes then
is passed on when the start has returned.

## Which jobs are light

Four functions of the game's are hooked, all or none:

| Function | What the hook does |
|---|---|
| `FUN_1402aee80`, the loader's header read | marks the thread as in the texture loader while it runs |
| `FUN_14019e010`, makes and starts an object job | light for a texture's making (work class `C_140b61fd8`), and for a file read (`C_140b5ff20`) made in the texture loader: in the header read, or on one of WSMod's threads |
| `FUN_14019dca0`, makes and starts a function job | light for the header job (`FUN_1402af030`) and the decode job (`FUN_1402affc0`) after a light read |
| `FUN_14019e200`, reports a result | hands a light job its own |

**No job of the game's may depend on a light one:** the game's lists would never hear that it is done, and it would wait
for ever. So what depends on a light job is light too. If it cannot be, it fails as a job that could not be scheduled,
and the loader gives that one texture up.

A read, and the making after a decode, depend on nothing. Only there can a load go from one kind to the other. That is
what makes `wsmod\texture_jobs_off` safe: while the file is there those are the game's, and what already hangs on a
light job still ends as it began. The rule is `job_choice`.

## The threads

The header and decode jobs run on a pool of WSMod's: one thread less than `threads`, and at least one. `threads` counts
the main thread, as the other features' does, though it does none of this work; `auto` is as many as the job system has
workers. They take the jobs in the order they became ready.

The game's work asks which job it is running, to look at how the read before it went. So each thread puts a record like
a game worker's into the job system's thread-local slot: the job at `+0x08`, and 0 at `+0x00`, so that no wait takes it
for a worker that can help.

## What it gains

Measured 2026-12-27 with Wine and DXVK on a Ryzen 7 5800X3D (8 cores), on a ride and a run through Thayd, with
`texture_jobs_off` put there and taken away every 3.5 seconds:

| | With it | Without |
|---|---|---|
| Frames a second, 53 and 52 stretches | 127.5 | 123.9 |
| The main thread's time to start one load | about 25 µs | about 61 µs, 80 in the city |

Set against its neighbors, a stretch without it took 0.19 ms a frame more (95% range -0.05 to 0.48), and the slowest
1% of its frames 0.59 ms more (0.03 to 1.22). So the average gain, about 2%, may still be chance. There were 80 loads a
second on the ride and about 200 in the city; the bursts of up to 1,400 it was built for did not come up.

"With it" had the starts of the loads on a thread of WSMod's as well. That was taken out afterward, as it was worth 0.2
to 0.5% of the main thread's time. The 25 µs were measured without it.

`debug_log_counts` in `diagnostics.ini` logs every ten seconds how many light jobs were made, by step. `debug_check`
logs any that is older than ten seconds: one that never ended would keep the game waiting.

## What is not known

- What it does for the frame rate on Windows. It has been played with there and ran without trouble, before the switch
  and the hooks as they are here (from 2026-12-27 on), but was not measured.
- What it is worth in a burst of loads, and on a processor with fewer cores.
- What it is worth since the game's own jobs have no system event any more ([job-signals.md](job-signals.md)): that came
  after the measurement above, and makes the game's way cheaper. It is likely less.

`WaitOnAddress` needs Windows 8. Without it the feature says so and does nothing.

## Files

| File | What it does |
|---|---|
| `texture_jobs` | starts the parts |
| `options` | the settings |
| `loader_jobs` | the hooks and the off switch |
| `job_choice` | whether a job is light, the game's, or refused |
| `light_job` | the light job itself, without anything of Windows |
| `job_pool` | the threads, and what a light job needs of the system |
| `job_log` | the lines of `debug_log_counts` and `debug_check` |

`tests/wine/texture_jobs` runs all of it on stand-ins for the texture loader and the job system. `light_job`,
`job_choice`, and `options` have host tests as well.

## The game's side in detail

For whoever changes this.

### The loader

The loader object is `C_140b62010` (0x1a8 bytes, made by `FUN_140279ed0` -> constructor `FUN_1402ae670`). Fields used
here: `+0x38` the renderer, `+0x158` the file stream, `+0x160` a buffer (header, then data), and three **stage slots**,
each a pair {use count, job pointer}: `+0x168/+0x170` the header job, `+0x178/+0x180` the decode job, `+0x188/+0x190`
the create job. `+0x198`/`+0x1a0` hold the decoded mips. Errors go through `FUN_1402b1940(loader, hr)`.

For a `.tex` file (nearly all textures; `FUN_1402aebb0` picks the format):

| # | Step | Made by | Job | Runs on | Finished by |
|---|---|---|---|---|---|
| 1 | read the 0x70-byte header | `FUN_1402aee80` (loader slot 3, on the main thread) -> stream slot `0x58` = `FUN_1401d84b0` | object job: `FUN_14019e010` makes `C_140b5f570` around a read request `C_140b5ff20` (`FUN_1401d91c0`) | the stream's queue (its own lock, stream `+0x298`), asset threads | `FUN_1401da7c0` / `FUN_1401da930` -> `FUN_14019e200(job, hr, 0)` |
| 2 | header job `FUN_1402af030` | `FUN_1402aee80` -> `FUN_14019dca0` (flags `0xc`, call type 2, priority 2, context = loader), depends on 1, stored at `+0x170` | `C_140b5f620` (made by `FUN_1401c75d0`) | a game worker | the worker: `FUN_1401c89c0` then `FUN_14019e200` |
| 3 | read the rest of the file | `FUN_1402af030` -> stream slot `0x50` | object job, as 1 | as 1 | as 1 |
| 4 | decode job `FUN_1402affc0` (format 1) | `FUN_1402af030` -> `FUN_14019dca0`, depends on 3, stored at `+0x180` | `C_140b5f620` | a game worker | as 2 |
| 5 | make the D3D texture: `FUN_1402b08b0` (after a decode) or `FUN_1402af660` (format 0, straight after read 3) | `FUN_140279d70` (callers: only `FUN_1402aebb0`, `FUN_1402af030`, `FUN_1402affc0`), stored at `+0x190` | object job around `C_140b61fd8`, which queues itself on the renderer (list `+0x1aa8`, lock `+0x1a80`, semaphore `+0x1aa0`) | the renderer's loading thread `FUN_140279ba0` (started by `FUN_1402765b0`) | that thread: `FUN_14019e200(job, hr, 0)` |

Then the main thread uploads (`FUN_1402a0ca0`, from the load's resolve `FUN_1402a1960`).

Other formats (`.dds`, `.tga`, ...) go straight to step 5 with `FUN_1402b0970`. The game also throttles load starts
(`FUN_14029cec0`): at most 20 under way at once (`DAT_140c657a8` against a table at `DAT_140c40660`, by the mode at
`*DAT_140c63750`). A load over the limit is parked (loader `+0x0c`), and only its readiness check begins it, when it
asks and there is room again, on the thread that asks and under the loader lock `DAT_140c79b50` (loader `+0x10` is 1
meanwhile). What begins there is the header read; the file is open already.

### What is like it, and is left alone

- `C_140b61b40` (its start `FUN_140298b30`, its readiness check `FUN_14029b430`) is the texture loader of the game's
  Direct3D 9 renderer. Every way to it from a renderer begins in that one's method table (`0x140b60e70`), and the game
  runs on the Direct3D 11 one (`0x140b61270`). So it never runs.
- `FUN_14029b9f0` reads only a texture's header, for its size and how many levels it has. Both renderers ask for that
  when they first meet a file (the Direct3D 11 one in `FUN_14027af80`), and keep the answer for as long as something
  uses it. It is one read and one function job (`FUN_14029bf30`), and these are the game's. How many there are was not
  counted. In four minutes in and out of a city (2026-12-22) 40,348 loads were of 6,243 files, so if each file was asked
  for once that is about 54 jobs a second, against some 870 that `texture_jobs` keeps off the lock.

### Who calls what on the texture jobs

| Caller | Calls |
|---|---|
| the readiness check `FUN_1402b1ae0` (loader slot 4; also through the upload, with no time limit) | for each stage: use count +1, **slot 4** (wait, with the caller's budget), use count -1; ready when all three say done and `+0x14` is 0 |
| the loader's cleanup `FUN_1402ae760` | for each stage: **slot 13** (cancel), **slot 4** with no time limit, then **slot 1** (release) when the use count reaches 0 |
| the header and decode jobs themselves | the **current job** from the job system's thread-local record (`TlsGetValue(PTR_140c63758 + 4)` -> record `+0x08`), its field **`+0x60`** (the job it depended on), and that job's **slot 5** (status of result 0) |
| the read request `C_140b5ff20` | the job's **slot 3** (state, `+0x28`), and it reports the result with `FUN_14019e200` |
| `FUN_14019dca0`, `FUN_14019e010` (the makers) | **slot 11** (start), **slot 1** if the caller keeps no pointer |
| `FUN_14019e200` (report a result) | writes result `[index]` = {1, hr} at `+0x18`, `+0x14` -1; at 0, takes the global lock and completes the job (`FUN_1401c6280`); **slot 1** |

### Job layout (base class `C_140b5f830`, constructor `FUN_1401c5c80`)

`+0x08` references (32 bits), `+0x0c` kind flags (8 = object job), `+0x10` number of results, `+0x14` results still
due, `+0x18` the results array ({done, hr} each), `+0x20` the done event, `+0x28` state (0 new, 1 waiting for what it
depends on, 2 queued, 3 running, 4 done), `+0x2c` priority, `+0x38` the thread running it, `+0x40/+0x48` a function
run at completion, `+0x50` links to what it depends on, `+0x58` links to what depends on it, `+0x60` the job it was made
to depend on, `+0x68` call type, `+0x70` context, `+0x78` function, `+0x80` argument, `+0x88/+0x90` run-queue links,
`+0x9c` workers started. An object job keeps its work object at `+0x68`.

All five job classes share slots 0-14 (the machinery, most of which takes the global lock) and differ in 15-20:

| Slot | Function | What |
|---|---|---|
| 0 / 1 | `FUN_140001e50` / `FUN_1401c63e0` | add a reference / release |
| 3 | `FUN_1401c6410` | the state (`+0x28`) |
| 4 | `FUN_1401c6420` | wait, with a budget: 0 = only look; a non-worker thread waits on the done event |
| 5 | `FUN_1401c66d0` | the hr of result *n* (no lock) |
| 9 | `FUN_1401c6c30` | add something it depends on (lock) |
| 11 | `FUN_1401c6f60` | start (lock): run at once if nothing is pending (`FUN_1401c60b0`), else wait |
| 13 | `FUN_1401c71f0` | cancel (lock), also cancels what it depended on |
| 14 | `FUN_1401c73a0` | wait and reset for reuse (not used on texture jobs) |
| 16 | `FUN_1401c7a90` (`C_140b5f620`), `FUN_1401c7ee0` (object job) | queue for a worker / start the work object (its slot 2) |

### How a worker runs a job

The worker thread (`FUN_1401c8750`) takes the global lock, takes the highest-priority job off the run queues
(`PTR_140c63758 + 0x78..`), sets it to running, lets go of the lock, and calls `FUN_1401c89c0`: that sets the
**current job** in its thread record (`record + 0x08`), calls the function by call type (type 2: `hr = fn(context)`),
puts the old current job back, and reports with `FUN_14019e200`. A thread record is 16 bytes: `+0x00` 0 or 1 (the
waits treat 1 as "a worker that can help"), `+0x04` running, `+0x08` current job. The main thread's record is at
`PTR_140c63758 + 0x68`.
