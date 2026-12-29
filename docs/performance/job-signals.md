# How `job_signals` works

The game hands much of its work to a job system: a queue of jobs and a pool of worker threads that take them. For
every job it makes an event of the system's, so that a thread can sleep until the job is done. `job_signals` has the
jobs do without: whether one is done is kept in 4 bytes beside it, and the system is asked only when a thread really
sleeps.

It is on by default. It checks the game's code first (build 16042) and does nothing if it is another. What else WSMod
changes about the job system is in [job-workers.md](job-workers.md) and [texture-jobs.md](texture-jobs.md).

## What the game does

For each job, in this order:

1. The job's constructor (`FUN_1401c5c80`) has an event made for it: `CreateEventW`, manual reset, not signalled.
2. The job is done. Under the job system's one lock (`PTR_140c63758`), which every thread of the game takes, it is
   marked done and the event is signalled: `SetEvent`, in `FUN_1401c6280`.
3. Who waits for it is woken. On 2026-12-19 80% of the signals had nobody waiting.
4. With the job, the event is closed: `CloseHandle`. A few jobs are kept and used again instead; the event is then
   reset.

On Windows these are calls into the kernel. Under Wine some of them go to another process, the Wine server, and back.
One thread, 20,000 events, under the runner the game is played with (Wine 11.0 with `ntsync`, 2026-12-27); another
Wine (11.23) gave the same within a microsecond:

| Call | Time |
|---|---|
| Make an event | 10.8 µs |
| Signal it for the first time | 13.4 µs |
| Signal it again | 0.5 µs |
| Look whether it is signalled | 0.9 µs |
| Close it | 10.7 µs |

A job's event is made, signalled once and closed, so it costs about 35 µs, and part of that with the lock held.

## What it does instead

The event object of the game's (class `C_140b5e790`, 24 bytes) has 4 bytes that nothing uses, between its reference
count and its handle. They hold the **gate** (`signal_gate`): whether the event is signalled, how many threads wait,
and how many times it was signalled.

- **Made:** the object is made as the game does it, with a gate and no handle. The game's own release closes a handle
  only if there is one.
- **Signalled:** the flag is set and the count goes up, in one step. Only if a thread waits is it woken.
- **Looked at, reset:** the flag is read, or cleared.
- **Waited for:** the thread adds itself to those who wait, then looks at the flag, and sleeps on the 4 bytes
  (`WaitOnAddress`, in `platform/address_wait`). As it is counted before it looks, a signal either sees it, or came
  first and is seen by it.

Four functions are hooked, all or none:

| Function | What the hook does |
|---|---|
| `FUN_1401a1070`, makes an event | makes a job's itself: told by where the call returns to (`0x1c5d4c`). Any other event is the game's, and its 4 bytes are cleared |
| `FUN_1401a0020`, `FUN_1401a0030`, `FUN_1401a0040`: signal, reset, wait | answer for an event with a gate; any other goes on to the game |

These three are the only code that uses an event's handle.

## Two rules that must hold

- **Done and signalled stay together, under the lock.** Jobs are used again: who waits sees the job done, resets the
  event and starts the job anew. A signal that comes after the lock lands on the next run. Two attempts at that hung
  the game ([tried-and-dropped.md](../research/tried-and-dropped.md)). Here only what a signal costs is changed, not when it
  comes.
- **A signal lets everyone go who waits at that moment,** even if the event is reset at once. The system's events do
  that by themselves. A thread that sleeps on a value looks again when it wakes, could find the flag gone, and would
  sleep on. That is what the count is for: a wait ends when it has gone up since the wait began.

## The off switch

While `wsmod\job_signals_off` is there, a new job gets an event of the system's, and it is used in the game's own way.
Jobs made before keep what they have, so it can be turned at any time.

## What it gains

Measured 2026-12-27 with Wine and DXVK on a Ryzen 7 5800X3D (8 cores), in a city, all other performance features on,
with the switch turned every 3.5 seconds:

| | With it | The game's own way |
|---|---|---|
| Frames a second, standing (10 stretches each) | 85.1 (84-87) | 75.6 (74-77) |
| Frames a second, with walking about (20 and 21) | 90.0 | 78.4 |
| The slowest 1% of frames | 17.9 ms | 19.8 ms |
| Making a job's event | 0.2 µs | 14.9 µs |
| Signalling it | 1.2 µs | 15.4 µs |

Set against its neighbours, a stretch in the game's own way took 1.63 ms a frame more (95% range 1.35 to 1.92). The
game made about 3,650 jobs a second, 40 a frame, nearly all on the main thread, which holds the frame rate back there:
making their events took 47 ms of its every second.

From 2026-12-19 to 2026-12-27 `job_signals` kept the events and only left out the signals nobody waited for. That took
another spot from 51.4 to 54.0. How much of the gain above it had already was not measured.

## What is not known

- What it gains on Windows. These calls are likely much cheaper there, and the gain with them.
- What makes 40 jobs a frame, and whether all of them are needed.

`WaitOnAddress` needs Windows 8. Without it the feature says so and does nothing.

## Files

| File | What it does |
|---|---|
| `job_signals` | the hooks and the off switch |
| `signal_gate` | the 4 bytes, without anything of Windows |
| `platform/address_wait` | sleeping on a value and waking (`texture_jobs` uses it too) |

`signal_gate` has a host test with threads that really sleep. `tests/wine/job_signals` runs the whole on a small job
system of its own, while the switch is turned.
