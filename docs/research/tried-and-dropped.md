# Tried and dropped

Ideas that were built or measured and then not kept, with what was found. Read this before proposing an
optimization or a graphics change: most of these looked promising before they were measured. An entry says when it
would be worth trying again. Addresses are for `WildStar64.exe` build 16042.

Measurements come from the maintainer's machine (Linux, Wine through Bottles, DXVK, Ryzen 7 5800X3D, Radeon RX 7900
XT) unless an entry says otherwise. Frame rates are from busy places in the cities, where the main thread is the limit.

## CPU and the job system

- **Tracking Direct3D state per draw instead of asking for it** (2026-12-17). The graphics features' draw hooks call
  `Get` methods on the context for each draw. Following the `Set` calls instead (eight more hooks), prefiltering
  `near_draw` by the draw's index count, and caching the last depth buffer saved together about 2.1 ms of CPU a
  second, about 0.024 ms a frame. On DXVK a `Get` plus its `Release` costs about 5 ns; most of a hook's cost is the
  fixed hook overhead and the calls into each listener. Retry only if the number of hooked calls can be cut.
- **Not sending shader constants that repeat the last ones** (2026-12-22). Of the constant updates the main thread
  sends on the game's own renderer (`FUN_14027d500` to `FUN_14027e770`), about a third are byte for byte the last ones
  of the same stage and slot: 34% of 3,430 a frame facing a crowd in a city, 32% of 2,155 facing away. Sending those
  takes 0.10 and 0.05 ms a frame, and comparing every update to find them 0.09 and 0.05 ms. With `parallel_draws` off
  (10,640 and 5,140 updates) comparing cost slightly more than the repeats. Measured standing still, Wine and DXVK. Do
  not retry unless repeats can be known without comparing, or a driver is found where an update costs much more.
- **Read-before-write spin loops in the job system** (2026-12-17). The job system's global lock (`PTR_140c63758`) is
  taken with a spin loop that retries `lock cmpxchg` without reading first. Rewriting four hot loops in place to read
  first changed nothing measurable (main thread spinning 5.0% to 4.8% of its samples): the threads spin because the
  holder really holds the lock, not because they fight over its cache line. Do not retry.
- **The AMD occlusion-predicate and dynamic-texture switches** (2026-12-17). On AMD cards the game turns both off
  unless started with `/AMDOcclusionPredicates` and `/AMDDynamicTextures` (`FUN_140277890`). Started with both, the
  frame rate did not change, but that was on DXVK, which ignores predicates (its `SetPredication` is a stub), so it
  says nothing about them on Windows' own Direct3D 11. Little is expected there: they gate two
  `D3D11_QUERY_OCCLUSION_PREDICATE` queries, for lights out of sight, not culling of the world. Worth retrying only
  there, on an AMD card held back by the GPU. The dynamic-texture flag (renderer `+0xdc`) is never read: do not retry.
- **Signaling finished jobs outside the job system's lock** (2026-12-19). Two versions hung the game at once. One
  swapped a job's work pointer for a wrapper that read thread-local state, but several workers run a shared job at
  once. The other moved the "done" flag and its event outside the lock, but jobs are reused: the waiter restarts a
  job it sees done, and a late signal lands on the next run. Done and its signal must stay together under the lock,
  and a job's own fields (its work pointer, its state) must not be changed. `job_signals` takes another route: it
  keeps both under the lock and has the jobs do without a system event ([job-signals.md](../performance/job-signals.md)).
- **The main thread helping with jobs that others held back** (2026-12-27, `job_workers`). About 3.5 of the main thread's
  job waits a frame in a city begin on a job that waits for others (the render queue's merges, `FUN_1407c2470`), 0.8 ms
  a frame, and `main_help` looked at a job only when the wait began. Helping from the workers' jobs' own wait
  (`FUN_1401c7b70`), which comes after that, did not help with one such job: when it is queued, no token is left for the
  main thread, most likely as an idle worker is given it at once. 75.0 FPS against 74.5 (four 21 s windows each way, a
  tie). The hook stayed there because it is simpler. For the same reason `level_dispatch` cannot be left to `main_help`:
  with 8 idle threads waiting on a semaphore, the thread that gave it 8 tokens got one back in 0 of 2,000 tries (Wine).
- **Working out looked-up poses ahead on other threads** (0.1.10 to 0.2.0, removed 2026-12-22). `parallel_poses` took
  the poses the character update looks bones up in off the main thread, up to 340 a frame. They turned out to be worked
  out only to tell how far away a character is; not asking for them does better (`distance_poses`), and left the
  threads nothing to do. Find out what a result is used for before making it faster to get.
- **Building `occlusion_cull`'s map on several threads** (2026-12-19 to 2026-12-28, its `threads`). It took 0.104 ms of
  the main thread with eight threads, most of it waking them. The same map made in one pass over the grid, in floats
  from one camera to the other and four cells at a time, takes 0.07 ms on the main thread alone.
- **Skipping the poses of hidden models** (2026-12-19). Hidden models' poses cost about 0.19 ms of the main thread
  a frame in a crowd, out of about 2.5 ms for all poses. Not worth the risk of a model drawn with an old pose.
  (That counted only models neither the camera nor the shadow map drew. Characters the shadow map draws though their
  shadows are out of view cost more, and `pose_cull` leaves those out, with no old pose used.)
- **Working out the poses of shadows in view less often** (2026-12-22). For characters out of view whose shadow, near
  their feet, is in view: 0.04-0.14 ms of the main thread a frame in a city. Not worth a shadow that moves in steps.
- **Hiding decals behind walls** (2026-12-22). The game lists them (scene `+0x1508`, and another list at `+0x14f0`)
  through the box test `occlusion_cull` has a say over, and draws each with a stencil volume and an occlusion query. In
  two city spots there were none at all. Worth another look where there are many. (Hiding characters, first dropped here
  because their poses alone cost nothing, was measured again with their draws, and is `hide_characters`.)
- **Waking fewer `parallel_poses` threads for small batches** (2026-12-20). The batches are always larger than the
  thread count, so there was nothing to gain.
- **Culling the prop list by tile** (2026-12). Skipping tiles whose props' combined bounding box is out of view
  removed no props: props reach far outside their tile's ground box (up to about 730 m across and 400 m up). Dropped
  together with the work on the prop list's jobs.
- **Leaving unseen ground tiles out of the sun's shadow map** (2026-12-22). 16 to 39 of about 70 tiles could go, with
  no gain over leaving the props out (`occlusion_cull` does), facing the crowd or away from it.
- **Running the user interface on another thread.** About 1 ms of the main thread a frame, but it is driven by the
  interface's scripts and depends on the order things run in. Not worth it.
- **Taking more pose work off the main thread** (2026-12-21). In a busy city the main thread spends about 2.8 ms of a
  19 ms frame on skeletal poses. Counted by caller, 96% of it is its own share of the game's object update
  (`FUN_140310e70`), which `job_workers` already splits evenly between it and the workers: without that share it would
  wait for them. About 37 poses a frame are worked out a second time when the view changes from the shadow map's to
  the camera's, and take 1.5 ms, but timed step by step only the first step (0.06 ms) had been done before: the bones
  and the attached models are worked out once. There is nothing to reuse. Measured standing still, Wine and DXVK.
- **Leaving out the grass behind things** (2026-12-23, `occlusion_cull`). The squares of grass and small plants go through
  the same test as props and terrain tiles (`FUN_1403621e0`'s call of `FUN_14035bdf0`, returning to `0x3626fd`), so
  hiding them took few lines. It hid 1 of 25 squares in view in one spot and none of 27 in another, where 44 to 56% of
  the props and 27 to 44% of the terrain tiles were hidden. Grass reaches only 128 m and a square is 32 m wide, so some
  of it nearly always shows. Plants stand up to 5.5 m high, out of the game's box (the ground and 1 m around it), so
  the box has to be higher; without that, 4 of 24 would have been hidden, with their tips. All the grass the `foliage`
  feature adds at 3x costs about 0.2 ms a frame, so there is little to win. Do not retry for whole squares.
- **Sorting the render queue without the game's jobs** (2026-12-19 to 2026-12-20, `queue_sort` in `parallel_sorts`).
  The game sorts each pass's list as jobs (`FUN_1407c2470`). WSMod sorted it on the calling thread by keys read once
  for each item. While the job system's lock was busy that took a city spot from about 67 to 73 FPS. Once
  `job_signals` and `texture_jobs` had quietened the lock it lost: 55.7 and 55.5 FPS against 56.0 and 56.8 with the
  game's sort, and the main thread was on the CPU 80.7% of the time against 74.4%. The comparisons are the cost
  (materials and textures through virtual calls, about 35,000 a frame), and the game spreads them over workers that
  have little else to do. Worth another look only if that lock is the limit again. The two sorts that compare a few
  numbers are another matter: those are done whole (`square_sorts` in `job_workers`).
- **Sharing out recorded draws by what each was timed at** (2026-12-29, `parallel_draws`). In the see-through pass one
  piece of 24 took twice as long as the others and was nearly always the last: six chimney smokes next to each other,
  ribbons of over a hundred pieces, counted as any small effect. Every draw was timed on its own (a model 2.1 us, in the
  see-through pass 3.5, a building 4.9, particles 4.4, a ribbon 1.2 and 0.13 a piece) and the calls were cut by that.
  Switched back and forth in Thayd, the see-through fork took 0.313 ms instead of 0.325, but the scene's 0.650 instead
  of 0.633: nothing gained. Times taken one by one, with eight threads at work, are not what a piece of them takes.
  Not tried: only the ribbons by their pieces, which is worth about 0.01 ms, and making the later pieces smaller.

## Streaming

- **`texture_budget` and `texture_loads`** (2026-12-19). `texture_loads` started the game's texture loads on a
  thread of WSMod's own; it worked, with no gain in frame rate. Both were removed, with their probes. The first-visit
  drop came from the job system's global lock, not from the loads themselves (see
  [first-visit-stutter.md](first-visit-stutter.md)). `texture_jobs` keeps the loader's jobs off that lock,
  which does help.
- **Moving the load starts off the main thread, a second time** (part of `texture_jobs` from 2026-12-20 to
  2026-12-27). With the loader's jobs off the lock, starting a load takes the main thread about 25 µs, and handing it
  to a thread of WSMod's 2 µs. That is 2 ms in a second of riding (80 loads a second) and 5 ms in the city (200): 0.2
  to 0.5%, and no difference in the frame rate that could be told from chance. In single frames, riding: 0.19 ms at
  most in 99% of them and 1.86 in the worst, and never the reason for a slow one; at most 94 loads began in one frame.
  It took 530 lines, a queue, and a hook on the loader's readiness check, and had three faults mended. Worth another
  look only if bursts of a thousand loads a second show in play. Then do not have the game's own readiness check
  (`FUN_1402b1ae0`) wait on the loader's "being started" field (+0x10): run outside the game, it took one of the 20
  places for loads under way and never gave it back in 3% of the waits without a limit and 81% of those with 100 ms.
- **Fewer `texture_jobs` threads, or a lower thread priority for them** (2026-12-20). With 3 threads or 1 instead of
  7 the steady frame rate was the same, and textures arrived later. `SetThreadPriority` succeeds under the Wine
  runner used for testing, but the Linux threads' priorities do not change, so priorities do nothing there. Untested
  on Windows.
- **Moving the parked texture loads off the main thread** (2026-12-21). The game holds back loads over 20 under way,
  and begins each later in a readiness check, mostly on the main thread. Measured in one session (Wine, DXVK): 371
  loads were parked while the world loaded and none in the 5.5 minutes of running after it, with up to 4,900 load
  starts in 10 seconds. The main thread began 42 left over from the loading, 1 ms together. All its readiness checks
  that may not wait took 0.8 ms in the worst second. Not built. Worth another look if a log from another PC (a slower
  disk) shows loads parked during play.

- **Keeping textures the game lets go of, so they need no second load** (2026-12-22, measured, not built). In four
  minutes in and out of a city (Wine, DXVK, eight cores) 85% of 40,348 loads were of a texture loaded before: the game
  drops a texture as soon as nothing uses it and loads it again seconds later, first its smallest level and then finer
  ones, and it loads a smaller copy when the finest is no longer wanted. But they are cheap: ready 0.4 to 2 ms after
  being asked for, 0.07 to 0.8 ms of decoding each. Decoding took 0.19 of a core on average and 0.43 at most, all on
  `texture_jobs`' threads, a third of it for loads plainly not needed. The renderer's one texture-making thread was at
  most 4% busy. The only long waits, up to minutes, were loads the game had held back while the world loaded, begun
  when something first used them. Worth another look for a PC with few cores or a slow disk.

- **Doing less twice while `lod` loads** (2026-12-26). Each solid model is simplified once to learn how coarse it can be
  and again to be made, and a model that is to have two forms is read again for the second. Outside the game, on real map
  files: without the second simplification loading takes 4.8 s in place of 4.9 with 7 threads, and 8.1 in place of 8.4
  with 3; with the shape shared between the forms 4.9 as before, and more memory. All threads are busy by then, and
  opening files is most of it. Worth another look only if loading waits for one thread again.

## Graphics

- **SMAA in place of the game's FXAA** (2026-12-15 and 2026-12-25). It worked both times, never on top of FXAA. The
  second time it could be switched against FXAA, CMAA2, and no smoothing while the game ran: at 3440x1440 the maintainer
  could not tell it from FXAA. On a drawn picture its error against the same drawn 64 times as finely was 2.0 of 255, CMAA2's
  2.2, FXAA's 4.2; it took 0.15 ms of the GPU, the other two 0.11. So CMAA2 was kept (`cmaa2`). What helped both: edges
  found by color, not only brightness, and mixing light, not the stored numbers. In motion they
  differ: CMAA2 alone flickers 18 to 36% more than FXAA, which softens what stands out from the pixels around. That takes
  the last frame (`cmaa2` has a part of it since 2026-12-26) or a larger picture (supersampling).
- **More of the last frame in `cmaa2`** (2026-12-26, on moved screenshots). Near by 70% or more is hardly calmer than half
  and blurs (0.7 of the fine detail, where half leaves 0.9). Far away, not held to the colors around, distant towers are
  a little calmer still, but sparks before them leave trails three times as long.
- **MSAA** (2026-12-25, not tried). The game lights its picture from several others (color, normals, depth); with MSAA
  each would hold several samples a pixel, and every shader of the game's that reads them would have to be replaced.
- **Snapping the shadow map to whole texels** (2026-12-17, tried twice). Rounding the map's zoom and offset to keep
  shadow edges from crawling as the camera moves rounded the maintainer's usual zoom down to x1.00: about 2.7 cm a
  texel instead of about 2 cm, visibly softer. No edge crawl was seen without it. Retry only if crawl is seen.
- **Fine detail on models** (2026-12-17, shelved). The terrain's grain (`terrain_detail`) could go on buildings
  and boulders: `ModelPS` has the terrain's layer layout, but it has 16,958 variants, 20-29% of its layer reads clamp
  (and must be skipped), and many model textures are small. Not rejected: nobody has measured whether models look
  blurred. Start, if ever, with a debug-only patch that tints pixels by texels per pixel.

- **Light kept above white: float light targets, a highlight roll-off, more bloom** (2026-12-21, `lighting`). The game
  adds up its light in 8-bit targets that cut off at white, though its bloom keeps light up to 4 times that. Making
  the three targets 16-bit float works, but little is lost to begin with: about 40% of the picture is above white when
  looking up at a daytime sky, nearly all of it by less than a quarter, and otherwise 0.01 to 0.5% (the sun, lit
  screens, glints, up to 8 times white). Rolling colors off above 80% of white, their hue kept, looked worse: the
  sun on water and the sky lost their brightness, and the original looked more dynamic. Without the roll-off, with
  bloom from light up to 2 times white instead of 1, the maintainer saw no difference (a view of water with 0.07% of
  the picture above white). It costs about 60 MB of video memory at 3440x1440; its GPU time was not measured, nor was
  it run on Windows. The code is on the maintainer's local branch `lighting-experiment`. Retry only for something that
  needs the light above white, and never by dimming what the game draws bright.
- **More of the sky's light in the shade only** (2026-12-23, `lighting`'s `shade_percent`, 130). The sky's light at 135%
  everywhere made the shade under trees brighter but blew out sunlit grass, so this made it 30% stronger and had
  `shadows` take that away again where the sun shines, through the ambient-occlusion slot `ssao` has the game read. It
  cost no draws, but tied three features together and worked against what `lighting` is for, a sun that stands out from
  the shade. Without it the maintainer found the light under the canopy good. If that shade seems too dark, try
  `ssao`'s `strength` first.
- **Other ways to a distance without a wall of white** (2026-12-24, before `distance_render` was as it is, each seen by the
  maintainer in Algoroc). Less haze alone: the white is not haze but the far land itself, which the game fills with the
  sky's colors, and the fade into them before the view distance. The game's far land under the pictures its map is made
  of (a pixel a meter): blocky, blurred once smoothed, and noise in place of rock looked like grit. Its shape has a height
  every 8 m, up to 11 m off the real ones, so cliffs jumped, and sky showed through where they met. The detailed ground
  drawn further than what stands on it (scene `+0x88` for the ground, `+0x10a0` for props): it works, 0.2 GB more memory,
  but 108 instead of about 120 frames a second at 1200 m, and still white behind that.
- **Fading the far land into the sky by making it see-through from 1200 m on** (2026-12-25, `distance_render`). It hid the
  line in which the land ended, seen from a taxi, but the rings and stars showed through the mountains, and a peak half
  gone looked like the ghost of another. The haze fades it now, and only the last 250 m, which that has all but hidden,
  are see-through.
- **Large trees and buildings drawn up to 300 m behind the view distance** (2026-12-25, `distance_render`), if they are
  twice as large on the screen as the least drawn. It had the ground's squares loaded out to 964 m instead of about
  640, which is about twice the objects. The maintainer found the frame rate "a lot lower", and had it back in the build
  without it; it was not measured, nor which part of it cost that much. Buildings still popped in. Retry only if the
  far objects can be known without loading all that stands around them.
- **Other ways to draw `godrays`** (2026-12-24, each seen by the maintainer in Celestion or on a frame captured there).
  Light for all sunlit air washed the whole view out. Less of it the more of a line's air is sunlit took the wash away,
  and the tops of the beams with it, where most of the air is: they seemed to start 10 to 15 m overhead. 24 steps a line
  left a woven texture, and smoothing that every way made the edges soft. Beams seen from the side or from behind were
  "random bright streaks", and those down among people and things were in the way. The game's own LightShaftPS does not
  read the shadow map: it draws scrolling waves, for under water.
  Ending the beams where the shadow map ends (2026-12-26; air outside of it counts as sunlit): on a made-up forest, the
  beams with the game's map at 2048 were 0.96 alike to those with one that has no end, and ended with the map 0.90; at
  1024 0.76 and 0.58. What counts as sunlit everywhere hardly shows, as beams are the difference to what is around.

- **Leaving out of the shadow maps around the player what casts no shadow that shows** (2026-12-26, `shadows`). The
  game's own map leaves out what is out of view with its shadow; the frames that render only what is around the player
  do not. Told of the camera there too, `occlusion_cull` and `pose_cull` left out 9% of the items (430 to 392), and the
  frame rate was the same within its noise (147.8 and 148.8 FPS, five rounds of 10 seconds each). Not measured in a
  dense crowd, and a frame limit may have been on. Worth another look only where many stand behind the camera.
- **An overview of the shadow maps around the player** (`shadows`; in from 2026-12-22 to 26). The nearest depth in and
  around each 32x32 texels, made each time a map was drawn, so that one read told where nothing casts a shadow. It was
  from before the filter works by blocks of 4x4 pixels, and cost more than it spared: at 3440x1440 the filter took 0.51
  to 0.59 ms of the GPU with it and 0.35 to 0.44 without, with the same picture; at 3840x2160 it was still 0.13 to 0.15
  ms dearer (one AMD card, DXVK, a made-up scene).

- **The characters' shadows on the water's surface** (2026-12-22). The characters near the player are taken out of the
  game's shadow map, and only our filter reads the map they are in instead. The water is lit by a `LightSunSkyPS` of
  its own (variant 14), which reads the surface's distance in meters from an R16G16_FLOAT texture, so the filter leaves
  it alone and those characters cast no shadow on it (their shadow on the ground under the water is there). Taught to
  read that distance, with the surface taken for level, the filter put the shadows in the right place, but they hardly
  show: the water's shader copies in the scene behind it, already shaded, and the sun adds only a faint tint and the
  glints. All the water switched between no sun and full sun was "very, very subtle" on clear water. It cost an
  estimated 0.35 to 0.5 ms of the GPU a frame (of about 9, at 3440x1440), and ran with no water to be seen too. Retry
  only if it is missed on murky water, which was not looked at, and then only on the part of the screen near the player.

- **Our own ambient occlusion: a visibility bitmask, at half size, kept from frame to frame** (2026-12-22, `ssao`; on
  the maintainer's local branch `ssao-bitmask`). One line a pixel, five samples to each side, everything seen having a
  thickness. At half the screen's size it cost 0.3 ms a round, but grass and shrubs looked smeared and flat, and thin
  leaves flickered. Keeping nine tenths of the frame before calmed them, but it can only follow the camera: the shading
  stayed where it was while plants swayed through it. At full size it looked right, at 0.74 ms a round. ASSAO, which
  replaced it, takes 0.60, keeps nothing, and in the same place the two could hardly be told apart, ours a little
  noisier between leaves. Whatever replaces ASSAO: judge it in motion, on swaying plants; and a flicker test that
  compares fixed places in the world calls shading that lags steady.
- **XeGTAO in place of ASSAO** (2026-12-22, `ssao`). It cost the same (0.45 ms against 0.46, in the game) and looked a
  little more natural on plants, but it is noisy by design and counts on antialiasing over time to even that out, which
  WildStar has not: there was a dark speckle on the ground at feet, round thin blades, and under creatures. Repeating
  the noise every 4 pixels, with two smoothing passes made to cancel just that, and counting thin things less, took it
  out of a test scene, but in the game it was only blurred. Do not retry.
- **Other ways to keep distant bushes from turning into dark blobs** (2026-12-23, `ssao`; what is kept is `loose_part`
  in `assao.hlsl`). Fading out only the round of grass and shrubs at 45 m changed nothing in the game: the bushes seen
  there are drawn with the scene. Counting how much around a point lies behind its surface hardly changed leaves and
  took the shading from the corners of boxes.
- **One averaging pass, or a horizon of 0.6 at a strength of 60, for grass and shrubs** (2026-12-23, `ssao`). The first
  was sharper, and with the second no fold in a sheet of grass showed, but together they were grainy in the game, with
  fine lines through the dark parts. A test scene of thin blades did not show it: use wide sheets.

- **The game's own lookup for the walls that grass comes out of** (2026-12-25, `foliage`'s `wall_guard`). A prop can
  give its solid triangles in a box (`FUN_140379840`, slot 13 of its table, with the kinds `0x40`), which would
  replace the reading of models and buildings in `solid_shape` and half of `wall_guard`. Both were run side by side in
  the game over 348 squares of ground, with 30 props and 11,600 triangles each. They leave out the same plants: 11 of
  1,044,431 differ. But the lookup took 1.9 ms a square, 14 ms in the worst frame, on the main thread, where it has to
  stay as it marks triangles in data that is shared; listing the props there takes 0.007 ms, and the rest is a
  worker's. That one would have had 2.2 ms a square in place of 2.9. Do not retry unless it can run on a worker.

- **Guarding the layers of models and buildings against a division by zero** (2026-12-29, measured, not built). Their
  shaders divide by the sum of the layers' squared weights without the 0.001 that the terrain's adds, so a pixel where
  all weigh 0 would be black. A test build painted and counted such pixels: none in 328 looks in two places. The
  numbers are in [rendering-review.md](rendering-review.md), finding 3. Retry only if someone reports black specks on
  models.

- **Sorting one kind of ribbon right** (2026-12-29, tried in the game). Ribbons with a cross-section sort one of their
  pieces by the depth of the other end. With it mended, and even with no sorting at all, the Medic's Discharge looked
  identical to the maintainer. The rest is in [rendering-review.md](rendering-review.md), finding 5. Do not retry.

## Startup and the window

- **Starting the game without command-line arguments.** The game needs `/auth` as its first argument (no program
  name: `args_fixer` strips it) and a non-empty value, or it exits before reading its realm table, and table strings
  cannot replace it: the check comes first. `/authNc` is needed to log in. So `custom_server` supplies both and
  `args_fixer` stays a feature of its own.
- **A time limit on the game's banner download** (`winhttp_timeout`). The exit hang came from the login screen's
  WinHTTP request to a host whose DNS no longer answers, waited for without a limit and joined at shutdown. A 10 s
  limit fixed it (added in `55ee39d`), and so did `url_mapper` sending the request to a host that answers;
  `url_mapper` was kept and `winhttp_timeout` removed (`a769006`). The limit is back in `custom_server` (`request_limit`,
  2026-12-28), as the banners follow the player's server now, which may not answer. The old one did not cover the wait
  for the answer to begin, which has a limit of its own (90 s).
- **Rules of the player's for the game's web addresses** (`url_mapper`: "old text -> new text", written over the old one
  in the table and the image). The player had to know the old addresses, the server was set in two places, and a new
  text could not be longer than the old. `custom_server` has a key for each address that is of use, and leads the game's
  pointers to texts of its own (2026-12-28).
- **Keeping the frame rate up when the game is not in focus on Windows.** One Windows player's frame rate halved
  (44 to 22) whenever another window had focus. Holding the timer at 1 ms with power throttling off, patching the
  game's check for an occluded window (RVA `0x29e44d`), and keeping the process's priority up each did nothing on
  that player's PC, and the module was removed. Still open: measure frame times on such a PC before guessing again.
