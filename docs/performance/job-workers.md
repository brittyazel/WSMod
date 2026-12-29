# How `job_workers` works

The game hands much of its work to a job system: a queue of jobs and a pool of worker threads that take them.
`job_workers` changes four things about it, so that the threads get in each other's way less and the main thread,
which holds the frame rate back in busy places, waits less.

It is on by default. Each part checks the game's code first (build 16042) and is left out by itself if it is another.
Ideas that were measured and dropped are in [tried-and-dropped.md](../research/tried-and-dropped.md).

## What the game does

- It starts one worker for each logical CPU, at most 32 (`FUN_1401c80a0`). All of them, and the main thread, take one
  lock for everything they do with jobs (`PTR_140c63758`), and spin while they wait for it.
- A job runs as one or more instances. A queued job gives the job system's semaphore a token for each, and a worker
  that gets a token takes the next instance. A job is done, and those who wait for it are woken, with its last
  instance.
- A worker that waits for a job runs others meanwhile (`FUN_1401c7b70`). The main thread is not a worker: it sleeps.
- It has two more kinds of job, which the workers never see: those only the main thread runs, and those done outside
  the job system, such as the reading of a texture.

## Fewer workers

The game takes the smaller of the logical CPUs and 32. The count wanted is written over that 32 (RVA 0x1c80dc), so it
still never starts more workers than there are CPUs, and nothing else in the game is told another number.

`workers = auto` is one for each physical core (half the logical CPUs if Windows does not tell the cores). The count is
kept in `core/job_system`, as the other features' `threads = auto` follow it. These count the main thread: with 8
workers a feature's work runs on the main thread and 7 threads of WSMod's.

## The object update

The game updates the objects of a scene a level at a time, parents before children (`FUN_140310730`). For each level of
more than one object it starts a job that runs the update loop (`FUN_140310e70`) once on every worker, and waits.

`level_dispatch` writes a call of its own over those 47 bytes (RVA 0x3109ea):

- For a level of up to 16 objects the main thread runs the loop alone. That takes about as long as waking the workers
  and being woken by them. When this was set, levels had 15 objects or fewer, or several hundred.
- For a larger one it starts the job, runs the loop as well, and then waits. The loop takes its objects one at a time
  with an atomic counter, so any number of threads can run it.

## The jobs the main thread waits for

`main_help` hooks `FUN_1401c7b70`, the wait of the jobs that the workers run. The game's job wait (`FUN_1401c6420`),
which all kinds share, ends in it once the job's priority is raised and no other job holds it back. On the main thread,
for a wait without a time limit on a job that is still queued, the main thread does what a waiting worker does:

1. It takes a token, without waiting. If there is none, every instance is taken: it stops.
2. It takes the next instance under the lock, and runs it.
3. It goes on until the job is done, and then lets the game's wait run.

A token for which there is no job is given back: a worker that is woken and finds nothing ends for good. A job run this
way may wait for another in turn, up to four deep.

`wsmod\main_helps_off` leaves these waits to the game while the file is there. The other parts have no switch.

`level_dispatch` cannot be left to this. When the workers are idle they are given all the tokens at once, and the main
thread would find none.

## The sorts of the land's squares

The game keeps the squares of land within the view distance in a list, and sorts it from near to far for each view: the
camera's, and that of the sun's shadow map (`FUN_140371550`). The pieces of the far land it sorts once a picture
(`FUN_140370f00`); with `distance_render` on that step is left out for the world. Both cut a list of more than 64 into
as many pieces as it has 64s, at most one for each worker. The pieces are sorted as jobs, and merged two and two as
jobs: about 12 for a list of 350.

For a shorter list both have a way of their own: they sort it whole, on the thread that asks, in the same order.
`square_sorts` takes out the jump that passes this by (2 bytes each, RVA 0x370f95 and 0x3715e8). It is the same rule as
for the small levels above: with so little to do, handing it out costs more than doing it.

The game's code run by itself, outside the game, took this long for a list sorted whole:

| Entries | 65 | 234 | 353 | 650 | 1,000 | 2,000 |
|---|---|---|---|---|---|---|
| Time | 3 µs | 13 µs | 27 µs | 60 µs | 95 µs | 200 µs |

The lists had 200 to 350 entries in the game, at view distances of 570 and 600 m.

## What it gains

Measured with Wine and DXVK on a Ryzen 7 5800X3D (8 cores, 16 logical CPUs), standing in busy places.

The number of workers, 2026-12-27, with all performance features on and the threads of the others kept at 8. One start
of the game for each, ten or eleven stretches of ten seconds:

| Workers | 16 | 8 (`auto`) | 4 |
|---|---|---|---|
| Frames a second | 70.2 (68-72) | 74.9 (74-76) | 70.0 (69-71) |
| The main thread's share of the object update, a frame | 1.5 ms | 1.8 ms | 2.5 ms |
| The game's main draw pass, a frame | 2.4 ms | 2.1 ms | 2.2 ms |

With fewer workers more of the object update is left to the main thread. With more, other work on the main thread takes
longer, probably because there are more threads than cores and all of them take the same lock.

Earlier, each in another spot:

- 2026-12-17, 4 workers and `level_dispatch` together, before the other performance features: about 68 to about 91.
- 2026-12-20, `main_help`, by its off switch: about 56 to about 57.5.
- 2026-12-19, the sorts: about 2,800 jobs a second fewer. What that is worth in frames was only measured together with
  the render queue's sort, which WSMod did as well then: 55.1 to 56.9. That sort was taken out later
  ([tried-and-dropped.md](../research/tried-and-dropped.md)), so the number is not that of `square_sorts`.

`debug_log_levels` in `diagnostics.ini` logs every ten seconds the levels and their sizes, the main thread's time on
them, and the waits it helped with.

## What is not known

- What is best with more than 8 cores. `auto` has no limit but the game's own 32, and none was set, as 16 workers on 8
  cores say little about 16 workers on 16.
- Whether the sorts are better whole at the longest view distances too, where the lists are longer. The game's way might
  be quicker there, the more so since its jobs have no system event any more ([job-signals.md](job-signals.md)).
- It has been played with on Windows, but not with the hook and the way of setting the count that are described here
  (from 2026-12-27 on).

## Files

| File | What it does |
|---|---|
| `job_workers` | starts the parts, and writes the worker count |
| `options` | the settings, and how many workers they come to |
| `level_dispatch` | the object update's levels |
| `main_help` | the jobs the main thread waits for |
| `square_sorts` | the sorts of the land's squares |
| `work_log` | the counts of `debug_log_levels` |

`tests/wine/job_workers` runs all of it on stand-ins for the game's job system.
