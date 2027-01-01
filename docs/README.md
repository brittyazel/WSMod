# Documentation

For players:

- [settings.md](settings.md): what every feature does, and its settings
- [DXVK.md](DXVK.md): running WildStar on DXVK under Windows

For developers:

- [ARCHITECTURE.md](ARCHITECTURE.md): the startup order, where everything is, and how to add a feature
- [RELEASING.md](RELEASING.md): making a release, and checking a downloaded one

How single features work, in folders named after those in `src/`:

- [graphics/](graphics): [cmaa2](graphics/cmaa2.md), [distance_render](graphics/distance-render.md),
  [foliage](graphics/foliage.md), [godrays](graphics/godrays.md), [lighting](graphics/lighting.md),
  [lod](graphics/lod.md), [shadows](graphics/shadows.md), [skybox](graphics/skybox.md), [ssao](graphics/ssao.md),
  [terrain_detail](graphics/terrain-detail.md)
- [performance/](performance): [job_signals](performance/job-signals.md), [job_workers](performance/job-workers.md),
  [occlusion_cull](performance/occlusion-cull.md), [parallel_draws](performance/parallel-draws.md),
  [pose_cull](performance/pose-cull.md), [texture_jobs](performance/texture-jobs.md)
- [features/](features): [custom_server](features/custom-server.md), [the diagnostics](features/diagnostics.md)

What was found out about the game, and what was tried:

- [research/tried-and-dropped.md](research/tried-and-dropped.md): ideas that were measured and not kept. Read it before
  proposing an optimization or a graphics change
- [research/first-visit-stutter.md](research/first-visit-stutter.md): why the frame rate drops in a new place
- [research/lighting-coverage.md](research/lighting-coverage.md): everything the game's lighting takes in, and what ours
  keeps, changes, and leaves out.
- [research/rendering-review.md](research/rendering-review.md): how the game draws a frame, function by function, with
  its bugs, wasted work, and dated methods
- [research/BEZGELOR_NOTES.md](research/BEZGELOR_NOTES.md): what the client expects from a server
- [research/protocol-findings.md](research/protocol-findings.md): the game's messages, from live captures; with
  [names for messages](research/protocol-name-candidates.md), [names for fields](research/protocol-field-candidates.md),
  and a [comparison with Bezgelor's names](research/protocol-upstream-comparison.md)
