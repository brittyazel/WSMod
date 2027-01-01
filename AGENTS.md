# AGENTS.md

Guidance for AI coding agents working in this repository. Read [CONTRIBUTING.md](CONTRIBUTING.md) (code standards,
layering, comments) and [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) (startup order, modules, adding a feature)
first. This file adds what those leave out and does not repeat them.

## What this is

WSMod is a client-side mod loader for the WildStar client (`WildStar64.exe`, build 16042): a `version.dll` proxy
written in C23 and built with MinGW-w64. It runs on Windows and under Wine or Proton. It changes game code by RVA,
always after checking the bytes there, and hooks Direct3D 11 through shared hooks in `src/platform/`.

## Build and test

```
meson setup buildDir --cross-file cross/mingw64.txt
meson compile -C buildDir                  # buildDir/version.dll and the example mods
meson test -C buildDir --suite host        # host unit tests, with ASan and UBSan
meson test -C buildDir --suite wine        # integration test under Wine
```

- Warnings are errors. A change is done when the build is clean and both suites pass.
- The Wine test runs a stand-in program (`tests/wine/probe`), not WildStar. Anything that checks the game's bytes
  logs that the code "is not the build this knows" and stops there, so the Wine test can only check behavior up to
  that point. Match log lines by their module prefix (`dxvk_load: ...`), because several modules use that phrase.
- A pixel or vertex shader of ours can be tested in the host suite: `tests/support/shader_run` runs it as it is compiled,
  without a graphics card (`tests/graphics/shaders`). It knows no compute shaders, and none that compare pixels side by
  side. What a card adds (rounding, smooth reads) is the test's to give.
- `meson test --suite wine` rebuilds only the test DLL. Run `meson compile` before using `buildDir/version.dll`.
- Show that a new test can fail: plant the bug it is meant to catch (undo the fix, flip the check), run the test
  and see it fail for that reason, then restore the fix. Say in the commit what was planted and what failed.
- `scripts/check_limits.sh` (part of the host suite) counts who takes a place in the shared lists that have a fixed
  number of them (the listeners of `d3d11/hooks`, say). Add a list like that to it.
- `scripts/check_layering.sh` (part of the host suite) enforces the include rules between `utils`, `platform`,
  `core`, and the features.

## Working with the game

- The repository holds no game code, decompiled output, or assets. Refer to game code by RVA or function address
  and build, and describe what it does in your own words. Never paste decompiled code into the repository, an
  issue, or a pull request.
- `wsmod/settings.ini` (player settings) and `wsmod/diagnostics.ini` (diagnostic features and `debug_*` keys) are
  read only when the game starts. Debugging and diagnostic features are off by default in the repository.
- Some performance features have off switches that work while the game runs: an empty file named `wsmod\<name>_off`
  in the game folder (`parallel_draws_off`, `parallel_buildings_off`, `parallel_see_through_off`, `skip_unseen_off`, `skip_distance_poses_off`,
  `occlusion_cull_off`, `hide_characters_off`, `hide_rooms_off`, `skip_unseen_shadows_off`, `skip_blobs_off`, `skip_far_shadows_off`,
  `skip_far_faces_off`, `reuse_ground_off`, `reuse_shadow_map_off`, `job_signals_off`, `main_helps_off`, `texture_jobs_off`,
  `bone_matrices_off`, `sky_reflections_off`): it
  works within a quarter of a second, as the folder is listed for all of them at once. `cmaa2_off`, `ssao_off`, `shadows_off`, `foliage_off`, `lighting_off`, `distance_render_off`, `lod_off`, `godrays_off`, `skybox_off`, `steady_wind_off`, and `terrain_detail_off` turn those
  whole features off the same way; `lighting_room_glow_off` and `lighting_hdr_off` each turn off one part of `lighting`. They make A/B tests possible without a restart.
- `wsmod.log` in the game folder is the evidence for what happened. Before judging a test, read that feature's own
  log lines and check they come from the build you meant to test.
- Under Wine, `/proc/<pid>/maps` of the game process lists every DLL file it has mapped: the check for which copy
  of a DLL (`d3d11.dll`, say) the game really loaded, beyond what the log claims.
- To A/B test with a player in the game, toggle the off-switch files yourself, on a timer, and read the result from
  the log. Ask the player once for the state the test needs (where to stand, what to do), and nothing else.
- Diagnostic features in `diagnostics.ini` help answer questions about the game: `packet_log` (server messages),
  `event_tracer` (which message fired which UI event), `frame_probe` (one frame's draws, read with
  `tools/frame_map.py`), and `message_injector`, which hands the game a patched copy of a server message it
  received. The patch offsets are into the decoded message, not the bytes on the wire. To aim a copy at the
  player's own unit, read the unit id from the first 4 bytes of `0x019B` (ServerPlayerChanged).

## Writing hooks and hot-path code

Each of these has hung the game or cost a day once:

- A detour must take every argument of the function it replaces and pass all of them on, and return its result:
  declare it through the function's typedef (see Code style). A probe that passed on 4 of a function's 8 arguments
  hung the game at start-up.
- Do not read a `_Thread_local` at the top of a hook that can run inside a wait or as a thread starts. MinGW's
  thread-local storage allocates on first use, the allocation waits, and the wait re-entered the hook: the game hung
  at launch. Check the thread id first, and keep main-thread-only state in plain statics.
- Never change a field of the game's job objects (a job's work pointer, its state), and keep a job's "done" and its
  signal together under the job system's lock: jobs are reused, and a late write lands on the job's next run. Two
  attempts hung the game.
- Nothing WSMod starts may wait without a time limit at shutdown. The exit hang came from a request waited on with
  `INFINITE` that the main thread joined when the game closed.
- Clock reads are not free: `QueryPerformanceCounter` costs about 69 ns a call under Wine. Keep timing behind a
  debug flag on hot paths, and use `__rdtsc` for fine timing, as `platform/d3d11/hooks/hook_cost` does. Per-draw
  `Get` calls cost about 5 ns on DXVK: tracking Direct3D state to avoid them was measured and not worth it.
- DXVK accepts things Windows' own Direct3D 11 refuses: a constant buffer whose size is not a multiple of 16 bytes,
  a `NO_OVERWRITE` map of a constant buffer without the driver reporting support for it. It also ignores
  predicates (`SetPredication` is a stub): on an NVIDIA card on Windows the game's predicate skipped WSMod's passes and
  left a "ghost" image with `ssao` or `shadows` that DXVK never showed (issue 1, fixed by `d3d11/predication`). A
  graphics change tested only under Wine and DXVK is untested on Windows: say so.

## Finding the cause of a problem

- Profile before blaming a cause: look at what the thread actually does in those seconds (by function, a burst
  against the steady state). A dip after launch was blamed on texture streaming for a day; a profile showed model
  drawing, held back by a leftover warm-up.
- When a precise check replaces a heuristic (a delay, a frame count, a retry), delete the heuristic in the same
  commit, or say in the commit why it stays. That warm-up was one: it outlived the check that replaced it.
- Before building something, ask whether the game already does it: look in the decompiled client for a function, a
  value, or a path of its own to call or change. Sorting two lists without jobs took two hooks and a thread, until it
  was seen that the game sorts short lists that way itself and one jump in each function keeps it from doing so with
  long ones.
- Ask the question from the side that has less to go through. Grass coming out of walls was first looked for tuft by
  tuft; going by the walls, and which grass each has in it, took a fraction of the time.
- Before proposing an optimization or a graphics change, read
  [docs/research/tried-and-dropped.md](docs/research/tried-and-dropped.md), and `git log` for the area: many ideas were measured and dropped, and the list says when one is worth retrying.

## Cohesion review of a feature

A feature that took many rounds to get working ends up as patches on patches. When the maintainer asks for a cohesion
review (also called a design review or "cohesivity analysis"; done for `distance_render` and `lod`), the question is:
would it be built this way if all that is known now had been known from the start, as one system that fits the game?

First the review, and no changes:

- Read all of the feature, its shaders and tests, what it shares in `platform/` and `utils/`, its `git log`, and
  [docs/research/tried-and-dropped.md](docs/research/tried-and-dropped.md). For each piece ask what it is for,
  whether that is still needed, and whether it is the best way to the result. Look for:
  - **Faults**: bugs, races, what happens at a change of world, on a lost device, at a low frame rate, with other
    settings (view distance, resolution), and when something is full or a file is broken. Limits that are reached
    without a word in the log.
  - **What the game has already**: functions, values, and hook points of its own. Look in the decompiled client for each
    thing the feature works out, decodes, or finds for itself. Say also where its own way is right, and why.
  - **Patches**: workarounds whose cause is gone, special cases that one rule would cover, the same thing done in two
    places, state that is kept twice, code for one type of thing where a row in a table would do.
  - **Cost**: work in every frame, or for every object, that could be done once, less often, or not at all.
  - **Shape**: files that do several things, what belongs lower down for others to share, parts without a test, names,
    comments, and documents that are out of date.
  - **Gaps**: what the feature was meant to cover and does not.
- Check what is found in the code, the decompile, the data, or a measurement, and mark what was only read. Several
  guesses in the first two reviews were wrong once measured.
- Report the findings by weight, in plain words, with what was looked at and is right as it is. Propose stages: faults
  first, then structure, then gaps. Do not fill it up with matters of taste.

Then, with the maintainer's word for each stage:

- One stage at a time, each built, tested, seen in the game, and committed before the next.
- A change of structure must not change the result: compare before and after on real data (checksums of what is drawn or
  made, the same counts in the game's log), and measure the cost again.
- Replace, do not add: what a new part makes needless goes in the same commit.

## Deploying to a game install

- Never copy into the game folder while the game runs. Make the copy conditional:
  `if pgrep -f WildStar64 >/dev/null; then echo "game running"; else cp ...; fi`. `pgrep ...; cp ...` only prints
  the check and copies anyway.
- Back up the installed `version.dll` (and any settings file you edit) first, and say where the backup is.
- Rebuild right before copying, and check that the DLL holds the change (`strings buildDir/version.dll | grep ...`).
  A DLL built from a stash or an older tree has been shipped to a test by mistake before.

## Fixed values

- Before writing a number, ask what it depends on and who else has it. What changes while the game runs is read from its
  source (`game/day_clock` for day and night); what follows from another value is worked out from it; only what nothing
  else sets is a number of its own. Values set apart drift apart.
- An address or a field of the game's that more than one file reads is in a layout header (`game/job_layout`,
  `game/time_limit`, `game/model_layout`, `game/square_layout`, `game/map_window_layout`, `foliage/plant_layout`, or
  the module that owns it); what one file reads stays there.
- A value that C and a shader both need goes into a header of only `#define`s and comments that both include
  (`shading.h`, `land_sizes.h`, `shadow_sizes.h`, `beam_sizes.h`, `thread_groups.h`). After a change to a `.hlsl` file or
  one of those, run `tools/build_shaders.py`; the host test `shaders_up_to_date` fails until then.

## Code style beyond CONTRIBUTING

- Prefer explicit code over dense one-liners: named intermediates, named parameters, spelled-out steps.
- Function pointers: `typedef RET CALLCONV Name(type name, ...);`, then `static Name* g_real_x;`, and declare each
  detour as `static Name x_detour;` so the compiler checks that it matches the function it replaces.
- `sizeof x` for an expression, `sizeof(Type)` only for a type name (and for a macro parameter).
- The maintainer's IDE (JetBrains) reformats C. Write what it leaves alone: an 8-space continuation indent, and 4
  before an initializer's closing `};`. Avoid the forms it mangles: compound literals (declare
  `const T x = {...};` instead), `_Atomic(T)` (use the `_Atomic` qualifier or the Interlocked functions),
  `name[static N]` parameters, and a cast on a dereference such as `(T)*p` (cast a local). Do not undo formatting
  the IDE has done. `.editorconfig` sets line endings and the final newline.
- Comment as CONTRIBUTING says: every function has a full `///` block or, when its header carries one, a short one.

## Commits and GitHub

- Commit only when asked, and never push, tag, or publish without being asked.
- Stage only the files and hunks you changed: the IDE may have reformatted other files. Read `git status` and
  `git diff` before committing.
- Commit messages follow `git log`: a short summary line, then a body that says why, what changed, and how it was
  tested (including what was planted). A commit made by an agent ends with a `Co-Authored-By:` trailer naming it.
- Anything posted to GitHub for the maintainer (an issue, a pull request, a comment, or a reply) opens with a note
  saying that an AI agent wrote it at the maintainer's request.
- Other repositories have their own rules (Bezgelor's AGENTS.md forbids attribution trailers, for one). Follow
  theirs when working there.

## Keep private things out

`NOTES.local.md` is git-ignored on purpose and stays out of commits. Never put paths from your own machine, private
host names or server addresses, account details, or captured game data in the repository.
