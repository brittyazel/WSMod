# Design: texture loads on jobs of WSMod's own, off the game's job lock

Status: built 2026-12-19 as `texture_jobs` (src/performance/texture_jobs); on by default since 0.2.0. One run into the square
(fresh session, with `job_signals`): lowest FPS about 46 against about 40 with `job_signals` alone; no unexpected
slot calls, no job older than 10 s, nothing refused, every load ended in a texture making (8,368 header jobs and 8,368
makings in the busiest 10 s); the game's own jobs fell by about 40%. A review afterwards fixed a cancel that could
reach a read's work while it was still being started (see "Cancel while starting"). Follows `docs/first-visit-stutter.md`, which explains why the job system's
global lock limits the frame rate when the player first runs into a busy place.

Addresses are RVAs (address minus `0x140000000`); `FUN_14xxxxxxx` names are the decompiler's. Everything here was
**read** from the decompiled code and the disassembly of build 16042; nothing below was measured, except where a run is named.

## The idea, in short

A texture load is a chain of five small jobs on the game's job system. Each takes the system's one global lock several
times (made, linked to what it waits for, started, finished, freed), and every thread of the game queues on that lock.
In the first-visit burst there are up to ~1,400 loads a second, so up to ~7,000 such jobs.

The game's texture code talks to its jobs almost only through the jobs' virtual functions ("wait", "status",
"cancel", "release"). So when the texture loader asks for a job, WSMod can hand it a **light job** instead: an object
that answers the same calls, runs its work on WSMod's own threads, and keeps its state with atomics and a private lock.
The game's other jobs are untouched. The texture work itself is the same game code, run the same way; only who runs it
and how it is tracked changes.

## What one texture load does today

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
meanwhile). What begins there is the header read; the file is open already. `debug_log_counts` counts them.

## What the game expects of a job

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

## The design

A performance feature, on by default since 0.2.0: `texture_jobs`.

### Light jobs

A light job is an object of WSMod's with the game job's layout where game code reads fields directly (`+0x08`, `+0x10`,
`+0x14`, `+0x18`, `+0x28`, `+0x60`; the rest zero), and its own vtable. Of the 21 slots it implements:

- **0 / 1**: references; at 0 it releases what it holds (what it depended on, the work object) and frees itself.
- **3**: the state.
- **4**: done -> 1; budget 0 -> 0; otherwise waits on its state word with `WaitOnAddress` (a futex under Wine: no
  event object, no `CreateEventW`/`CloseHandle` per job), up to the budget or with no limit.
- **5**: the hr of its result.
- **13**: as the game's `FUN_1401c71f0`. A function job still waiting passes the cancel on to what it depends on and
  otherwise does nothing (the game's function jobs never cancel themselves; the work then sees the read's "cancelled").
  An object job not started yet passes it on and ends with every result `0xa0230002` once its dependency is done; a
  started one has its work's slot 3 called (a read or a making then reports "cancelled" itself).
- every other slot: logs the slot and the caller's address once, then does what is safe (no-op, or "done"). With
  `debug_check`, this is how a call the reading missed shows up.

It never touches the global lock, the game's run queues or the game's dependency lists.

### Which jobs become light

| Hook | Becomes light when | Else |
|---|---|---|
| `FUN_14019dca0` (make and start a function job) | the function is `FUN_1402af030` or `FUN_1402affc0`, and what it depends on is a light job | the game's own |
| `FUN_14019e010` (make and start an object job) | the work object is `C_140b61fd8` (step 5), or a read request `C_140b5ff20` made while the calling thread is in the texture loader (a thread-local flag set around `FUN_1402aee80` and around the light header job's run) | the game's own |
| `FUN_14019e200` (report a result) | the job is light: store the result and complete it WSMod's way | the game's |

A light function job is made only when what it depends on is light too, so a chain is either all light or all the
game's: no light job ever sits in the game's dependency lists, and no game job ever waits on a light one through them.
Game code that waits on a light job does so through slot 4, which is WSMod's.

Reads (steps 1 and 3) of the texture loader stay on the stream's own queue and the asset threads, which finish them
through `FUN_14019e200` as today; only their job wrapper changes. Step 5 still runs on the renderer's loading thread.

### WSMod's threads

A pool of one thread less than `threads`, at least one (it counts the main thread, as the other features do; `auto`: as many as `job_workers` gives the game, as the other features do) with a private
queue (a slim lock and a condition variable, held for a few instructions). Each thread runs light function jobs: it
puts a 16-byte record of its own into the job system's thread-local slot, with `+0x00` = 0 (so the game's waits never
treat it as a worker that can help) and `+0x08` = the job, calls the function as `FUN_1401c89c0` does for call type 2,
clears `+0x08`, and completes the job.

Completing a light job (from the pool, or from `FUN_14019e200` for reads and step 5): store the result, set the state to
done, wake waiters (`WakeByAddressAll`), start each light job that depended on it (queue it on the pool, or for an
object job start its work object), drop the references. A small per-job list of dependents is guarded by a per-job
spin flag, never the global lock.

#### Cancel while starting

The game starts an object job's work and cancels it under its global lock, so a cancel never reaches a work object
that is still in its start (a read's cancel, `FUN_1401da6b0`, reads the job its start keeps). A light job marks its
work as starting under its own guard; a cancel that comes then is held back and passed on when the start returns. The
job holds a reference across the start, since the work may report, and the owner let go, before the start returns.

### Load starts off the main thread (`load_starts`, `start_loads_off_main`)

Added after the first runs. With the jobs light, a load's start (`FUN_1402aebb0`: pick the format, open the archive
file, make the header's read and job) no longer waits on the lock, but it still costs about 35-60 µs on the thread that
asks for the texture, nearly always the main one: up to ~490 ms in the 10 s of loading into the world. With
`start_loads_off_main = yes` (the default) the start is hooked and queued, with a reference on the loader and a copy
of the name, for one thread of WSMod's, which runs the game's own start; the caller is told "started" at once.

- The loader's readiness check (`FUN_1402b1ae0`, its slot 4) is hooked with it, or neither is: it skips
  stages that have no job yet,
  so a never-started loader would read as ready. For a loader still queued it answers "not ready" when the caller may
  not wait (budget 0, nearly every call), and otherwise runs the start there (or waits for WSMod's thread to finish
  it), then checks as the game would.
- A loader the game has let go of before its start ran (only WSMod's reference left) is released, not started.
- A start that fails ends in the loader's own failure path (`FUN_1402b1940`: error code at `+0x30`, marked done), as a
  later stage's failure does, instead of being returned to `FUN_140279ed0`.
- The queue is a ring of 4,096; when full, or on WSMod's own thread, the start runs in place. The file
  `wsmod\texture_starts_off` puts new starts back on the caller's thread while it exists.

One square run with it: low 48.2 FPS against about 46 without (one run each); every start ran off the main thread.

## What it does not change

- The order and the code of the work: the same game functions, the same results, the same error handling
  (`FUN_1402b1940`). Loads start on a thread of WSMod's (`start_loads_off_main`), throttled as the game does; the upload is unchanged.
- The game's other jobs (the scene update, the sorts, everything that is not a texture load).
- `job_signals`: light jobs have no done event, so its gate never sees them.
- `parallel_draws`: its `game_locks` wraps the readiness check and keeps recording threads out of the loader; the
  readiness check's calls on light jobs are slot 4 only.

## What could go wrong, and how it is covered

| Risk | Cover |
|---|---|
| Game code calls a slot the reading missed | every unimplemented slot logs its first caller; `debug_check` makes that a loud line; host tests call each slot |
| Something reads a job field directly that the light job does not fill | the light job copies the game layout for every field the reading saw read; the rest zero |
| A light job never finishes, so the cleanup's unlimited wait hangs | every path ends in a completion: work run, cancel before start, a read's or step 5's report; a debug watchdog logs light jobs older than 10 s |
| A read made for the texture loader is reported twice or never | `FUN_14019e200` already refuses a second report of the same result; a light read whose work object fails reports through `FUN_1401da930` like today |
| Mixed chains (a light job waiting on a game job in the game's lists) | never made: a function job is light only if what it depends on is light |
| The thread-local "in the texture loader" flag leaks to other reads | set and cleared around exactly two calls, on the thread making them; reads outside it stay the game's |
| Reused jobs (what hung the game twice) | texture jobs are never reused: the loader only waits, cancels and releases them (slots 4, 13, 1), never slot 14 |
| `WaitOnAddress` on Windows | exists from Windows 8 on (not on Windows 7); under Wine it is a futex. If it is missing, the feature turns itself off and says so |

`enabled = no` and a restart turn it off. No file switch turns the jobs off while the game runs (jobs made light stay
light); `wsmod\texture_starts_off` puts only the load starts back on the main thread.

## Expected gain

Up to all five jobs of every `.tex` load leave the global lock: up to ~7,000 jobs a second in the first-visit burst, by
the earlier counts most of the lock's traffic there (77% of all jobs while the world loads). By the same counts, standing
in the world it is ~19%. Each job also stops making and closing a system event. How much of that becomes frame rate is
not known until a run.

## Tests

- Host: the light job's state machine and the pool with fake work: dependencies in a chain, cancel before and during a
  run, waits with budgets 0, n and unlimited, references, a report arriving from another thread, a thousand chains at
  once, every slot called.
- Wine: the feature refuses the stand-in program (its code is not this build's).
- In game, one run into the square with `debug_log_counts` (light jobs made a second, by step; how many slow waits)
  and `debug_check` (any unexpected slot call; light jobs older than 10 s).

## Build order

1. The light job and the pool, pure enough for host tests; the slot table.
2. The three hooks, with the selection rules and the thread-local flag.
3. Logging (`debug_log_counts`, `debug_check`), README, ARCHITECTURE.
4. One run into the square.
