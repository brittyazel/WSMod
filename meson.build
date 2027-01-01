# meson.build - build definition for WSMod
#
# Cross-compiles the loader (a VERSION.dll proxy) for 64-bit Windows with MinGW-w64, and builds
# the host-side unit tests natively. See the README for the commands.
#
# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

project(
    'wsmod', 'c',
    version : '0.5.0',
    license : 'MIT',
    default_options : [
        'c_std=c23,c2x',
        'build.c_std=c23,c2x',
        'cpp_std=c++23,c++2b',
        'warning_level=2',
        'werror=true',
        'buildtype=plain',
        'optimization=2',
        'debug=false'
    ]
)

# The unit tests run on the build machine, so a cross build also needs a native compiler.
if meson.is_cross_build()
    add_languages('c', native : true)
endif

# C++ is only needed for the C++ example mod; the build works without a C++ compiler
have_cpp = add_languages('cpp', required : false, native : false)

# --------------------------------------------------------------
# ------------------------- Sources ----------------------------
# --------------------------------------------------------------
# the version string the loader writes to wsmod.log at startup
add_project_arguments('-DWSMOD_VERSION="@0@"'.format(meson.project_version()), language : 'c')

# a non-static function must be declared in a header ("public means in a header"); anything else is
# accidentally public and fails the build
add_project_arguments('-Wmissing-prototypes', language : 'c')

# src/platform/: the dangerous base. Everything that touches Windows, the game's code, or Direct3D 11 lives here,
# as small checked APIs and the shared hooks features register with; general modules at the top, d3d11/ and game/.
platform_sources = files(
    'src/platform/address_wait.c',
    'src/platform/clock.c',
    'src/platform/com.c',
    'src/platform/dialog.c',
    'src/platform/dll.c',
    'src/platform/encoding.c',
    'src/platform/files.c',
    'src/platform/hook.c',
    'src/platform/log.c',
    'src/platform/memory.c',
    'src/platform/process.c',
    'src/platform/spin.c',
    'src/platform/stack_trace.c',
    'src/platform/worker_pool.c',
    'src/platform/d3d11/compute_state.c',
    'src/platform/d3d11/constants.c',
    'src/platform/d3d11/fence.c',
    'src/platform/d3d11/full_state.c',
    'src/platform/d3d11/fullscreen.c',
    'src/platform/d3d11/hooks.c',
    'src/platform/d3d11/hooks/call_hooks.c',
    'src/platform/d3d11/hooks/create_hooks.c',
    'src/platform/d3d11/hooks/draw_hooks.c',
    'src/platform/d3d11/hooks/frame_hook.c',
    'src/platform/d3d11/hooks/hook_cost.c',
    'src/platform/d3d11/hooks/recorded_hooks.c',
    'src/platform/d3d11/lighting_draw.c',
    'src/platform/d3d11/lighting_gbuffer.c',
    'src/platform/d3d11/marks.c',
    'src/platform/d3d11/pass_state.c',
    'src/platform/d3d11/predication.c',
    'src/platform/d3d11/readback.c',
    'src/platform/d3d11/textures.c',
    'src/platform/d3d11/timer.c',
    'src/platform/d3d11/video_memory.c',
    'src/platform/game/character_list.c',
    'src/platform/game/closing.c',
    'src/platform/game/command_line.c',
    'src/platform/game/day_clock.c',
    'src/platform/game/dxvk_load.c',
    'src/platform/game/far_view.c',
    'src/platform/game/game_file.c',
    'src/platform/game/game_setting.c',
    'src/platform/game/image.c',
    'src/platform/game/ground_squares.c',
    'src/platform/game/land_squares.c',
    'src/platform/game/lighting_shaders.c',
    'src/platform/game/loading_screen.c',
    'src/platform/game/map_squares.c',
    'src/platform/game/messages.c',
    'src/platform/game/model_points.c',
    'src/platform/game/object_arrival.c',
    'src/platform/game/object_solid.c',
    'src/platform/game/render_sort.c',
    'src/platform/game/outdoor_light.c',
    'src/platform/game/pass_run.c',
    'src/platform/game/picture_file.c',
    'src/platform/game/clouds.c',
    'src/platform/game/far_glow.c',
    'src/platform/game/picture_range.c',
    'src/platform/game/picture_size.c',
    'src/platform/game/picture_shaders.c',
    'src/platform/game/render_stage.c',
    'src/platform/game/scene_view.c',
    'src/platform/game/sky_day.c',
    'src/platform/game/sky_light.c',
    'src/platform/game/sky_models.c',
    'src/platform/game/sky_set.c',
    'src/platform/game/sky_things.c',
    'src/platform/game/world.c'
)

# src/utils/: small generic helpers. They depend on nothing else in the project, so they build and test
# natively and any other layer may use them.
utils_sources = files(
    'src/utils/bc1.c',
    'src/utils/array.c',
    'src/utils/body_box.c',
    'src/utils/byte_pattern.c',
    'src/utils/cmdline.c',
    'src/utils/copy_age.c',
    'src/utils/handover.c',
    'src/utils/dxbc.c',
    'src/utils/ini.c',
    'src/utils/interval.c',
    'src/utils/shader_code.c',
    'src/utils/shader_rewrite.c',
    'src/utils/shader_scan.c',
    'src/utils/shadow_reach.c',
    'src/utils/text.c',
    'src/utils/view_sides.c',
    'src/utils/version.c'
)

# src/core/: WSMod's own rules: the feature contract, settings files, command-line chain, and mod loader.
# Built only on utils and the platform API, with no Windows headers; it never names a feature.
core_sources = files(
    'src/core/command_line.c',
    'src/core/job_system.c',
    'src/core/mod_loader.c',
    'src/core/mod_names.c',
    'src/core/settings.c',
    'src/core/settings_update.c'
)

# src/features/: individual features (fixes and enhancements), each in its own folder, built on core, platform, and utils.
# Its registry.c is the one place that lists them all.
feature_sources = files(
    'src/features/registry.c',
    'src/features/args_fixer/args_fixer.c',
    'src/features/args_fixer/strip_program_name.c',
    'src/features/custom_server/addresses.c',
    'src/features/custom_server/cmdline_supply.c',
    'src/features/custom_server/custom_server.c',
    'src/features/custom_server/game_addresses.c',
    'src/features/custom_server/language.c',
    'src/features/custom_server/options.c',
    'src/features/custom_server/report_sender.c',
    'src/features/custom_server/request_limit.c',
    'src/features/event_tracer/event_format.c',
    'src/features/event_tracer/options.c',
    'src/features/event_tracer/event_tracer.c',
    'src/features/frame_probe/options.c',
    'src/features/frame_probe/frame_probe.c',
    'src/features/frame_probe/frame_record.c',
    'src/features/frame_probe/object_ids.c',
    'src/features/light_probe/light_facts.c',
    'src/features/light_probe/light_probe.c',
    'src/features/light_probe/options.c',
    'src/features/time_of_day/time_of_day.c',
    'src/features/time_of_day/world_clock.c',
    'src/features/message_injector/options.c',
    'src/features/message_injector/message_injector.c',
    'src/features/message_injector/message_patch.c',
    'src/features/packet_log/number_list.c',
    'src/features/packet_log/options.c',
    'src/features/packet_log/packed_world.c',
    'src/features/packet_log/packet_log.c',
    'src/features/patch_times/patch_times.c',
    'src/features/sender_tracer/options.c',
    'src/features/sender_tracer/sender_tracer.c',
    'src/features/stack_dump/object_dump.c',
    'src/features/stack_dump/stack_dump.c',
)

# src/fixes/: the features that mend mistakes of the game itself, each in its own folder, built like those in
# src/features/. Its registry.c is the one place that lists them all.
fixes_sources = files(
    'src/fixes/registry.c',
    'src/fixes/addon_sizes/addon_sizes.c',
    'src/fixes/asset_names/asset_names.c',
    'src/fixes/asset_names/names.c',
    'src/fixes/asset_names/options.c',
    'src/fixes/asset_names/right_names.c',
    'src/fixes/flat_water/flat_water.c',
    'src/fixes/flat_water/water_patch.c',
    'src/fixes/item_icons/close_match_icons.c',
    'src/fixes/item_icons/correct_icons.c',
    'src/fixes/item_icons/icon_name.c',
    'src/fixes/item_icons/item_icons.c',
    'src/fixes/sky_seams/box_edges.c',
    'src/fixes/sky_seams/sky_pictures.c',
    'src/fixes/sky_seams/sky_seams.c',
    'src/fixes/steady_wind/steady_wind.c',
    'src/fixes/steady_wind/wind_damping.c',
    'src/fixes/wide_map/wide_map.c',
)

# src/gameplay/: the features that make the game nicer to play and use, each in its own folder, built like those in
# src/features/. Its registry.c is the one place that lists them all.
gameplay_sources = files(
    'src/gameplay/autoloot/autoloot.c',
    'src/gameplay/autoloot/loot_pace.c',
    'src/gameplay/autoloot/options.c',
    'src/gameplay/map_zoom/map_zoom.c',
    'src/gameplay/map_zoom/zoom_steps.c',
    'src/gameplay/registry.c',
)

# src/graphics/: the features that change how the game renders, each in its own folder, built like those in
# src/features/. Its registry.c is the one place that lists them all.
graphics_sources = files(
    'src/graphics/registry.c',
    'src/graphics/cmaa2/cmaa2.c',
    'src/graphics/cmaa2/cmaa2_passes.c',
    'src/graphics/cmaa2/fold.c',
    'src/graphics/cmaa2/fxaa_shaders.c',
    'src/graphics/cmaa2/last_frame.c',
    'src/graphics/cmaa2/view_motion.c',
    'src/graphics/distance_render/distance_render.c',
    'src/graphics/distance_render/far_camera.c',
    'src/graphics/distance_render/far_land.c',
    'src/graphics/distance_render/far_sea.c',
    'src/graphics/distance_render/ground_layer.c',
    'src/graphics/distance_render/haze.c',
    'src/graphics/distance_render/haze_hook.c',
    'src/graphics/distance_render/land_drawing.c',
    'src/graphics/distance_render/land_file.c',
    'src/graphics/distance_render/land_ground.c',
    'src/graphics/distance_render/land_patches.c',
    'src/graphics/distance_render/land_pictures.c',
    'src/graphics/distance_render/land_ranges.c',
    'src/graphics/distance_render/land_textures.c',
    'src/graphics/distance_render/late_squares.c',
    'src/graphics/distance_render/sea_drawing.c',
    'src/graphics/distance_render/sea_squares.c',
    'src/graphics/distance_render/object_list.c',
    'src/graphics/distance_render/object_reach.c',
    'src/graphics/distance_render/sea_map.c',
    'src/graphics/foliage/density_tune.c',
    'src/graphics/foliage/foliage.c',
    'src/graphics/foliage/grass_lean.c',
    'src/graphics/foliage/kept_lists.c',
    'src/graphics/foliage/kept_sets.c',
    'src/graphics/foliage/options.c',
    'src/graphics/foliage/plant_outline.c',
    'src/graphics/foliage/placed_plants.c',
    'src/graphics/foliage/solid_shape.c',
    'src/graphics/foliage/solid_things.c',
    'src/graphics/foliage/square_job.c',
    'src/graphics/foliage/square_limits.c',
    'src/graphics/foliage/square_log.c',
    'src/graphics/foliage/turned_plants.c',
    'src/graphics/foliage/wall_guard.c',
    'src/graphics/foliage/wall_sweep.c',
    'src/graphics/godrays/beam_height.c',
    'src/graphics/godrays/beam_passes.c',
    'src/graphics/godrays/godrays.c',
    'src/graphics/godrays/options.c',
    'src/graphics/lighting/game_lights.c',
    'src/graphics/lighting/game_passes.c',
    'src/graphics/lighting/surface_glow.c',
    'src/graphics/lighting/hdr_capture.c',
    'src/graphics/lighting/hdr_display.c',
    'src/graphics/lighting/hdr_look.c',
    'src/graphics/lighting/hdr_output.c',
    'src/graphics/lighting/hdr_swap_chain.c',
    'src/graphics/lighting/hdr_windows.c',
    'src/graphics/lighting/light_balance.c',
    'src/graphics/lighting/light_targets.c',
    'src/graphics/lighting/lighting.c',
    'src/graphics/lighting/options.c',
    'src/graphics/lighting/sky_suns.c',
    'src/graphics/lighting/tune_file.c',
    'src/graphics/lighting/world_skies.c',
    'src/graphics/lod/building_shape.c',
    'src/graphics/lod/forms.c',
    'src/graphics/lod/kept_textures.c',
    'src/graphics/lod/kind_list.c',
    'src/graphics/lod/kinds.c',
    'src/graphics/lod/lod.c',
    'src/graphics/lod/model_file.c',
    'src/graphics/lod/model_kind.c',
    'src/graphics/lod/model_pictures.c',
    'src/graphics/lod/model_pose.c',
    'src/graphics/lod/model_shape.c',
    'src/graphics/lod/model_sizes.c',
    'src/graphics/lod/models_ahead.c',
    'src/graphics/lod/object_types.c',
    'src/graphics/lod/placed_models.c',
    'src/graphics/lod/outside_only.c',
    'src/graphics/lod/simple_shape.c',
    'src/graphics/lod/simple_shapes.c',
    'src/graphics/lod/stand_in.c',
    'src/graphics/lod/stand_in_drawing.c',
    'src/graphics/lod/stand_ins.c',
    'src/graphics/skybox/added_moon.c',
    'src/graphics/skybox/model_matrices.c',
    'src/graphics/skybox/nebula.c',
    'src/graphics/skybox/orbit.c',
    'src/graphics/skybox/ring_shape.c',
    'src/graphics/skybox/sky_orbits.c',
    'src/graphics/skybox/sky_places.c',
    'src/graphics/skybox/skybox.c',
    'src/graphics/skybox/sun_disc.c',
    'src/graphics/ssao/assao.c',
    'src/graphics/ssao/lit_copy.c',
    'src/graphics/ssao/occlusion_passes.c',
    'src/graphics/ssao/options.c',
    'src/graphics/ssao/rounds.c',
    'src/graphics/ssao/sky_variants.c',
    'src/graphics/ssao/ssao.c',
    'src/graphics/shadows/shadow_pass.c',
    'src/graphics/shadows/near_maps.c',
    'src/graphics/shadows/near_casters.c',
    'src/graphics/shadows/near_draws.c',
    'src/graphics/shadows/shadow_cost.c',
    'src/graphics/shadows/shadow_switch.c',
    'src/graphics/shadows/shadow_filter.c',
    'src/graphics/shadows/shadow_lighting.c',
    'src/graphics/shadows/close_up.c',
    'src/graphics/shadows/pass_items.c',
    'src/graphics/shadows/blob_draws.c',
    'src/graphics/shadows/raster_states.c',
    'src/graphics/shadows/reuse_rule.c',
    'src/graphics/shadows/shadow_reuse.c',
    'src/graphics/shadows/sinking.c',
    'src/graphics/shadows/options.c',
    'src/graphics/shadows/shadows.c',
    'src/graphics/terrain_detail/land_patch.c',
    'src/graphics/terrain_detail/options.c',
    'src/graphics/terrain_detail/terrain_detail.c',
)

# src/performance/: the features that make the game run faster, each in its own folder, built like those in
# src/features/. Its registry.c is the one place that lists them all.
performance_sources = files(
    'src/performance/registry.c',
    'src/performance/job_signals/job_signals.c',
    'src/performance/job_signals/signal_gate.c',
    'src/performance/job_workers/job_workers.c',
    'src/performance/job_workers/level_dispatch.c',
    'src/performance/job_workers/main_help.c',
    'src/performance/job_workers/options.c',
    'src/performance/job_workers/square_sorts.c',
    'src/performance/job_workers/work_log.c',
    'src/performance/occlusion_cull/depth_readback.c',
    'src/performance/occlusion_cull/grid_age.c',
    'src/performance/occlusion_cull/hidden_characters.c',
    'src/performance/occlusion_cull/hidden_rooms.c',
    'src/performance/occlusion_cull/occlusion_cull.c',
    'src/performance/occlusion_cull/occlusion_map.c',
    'src/performance/occlusion_cull/options.c',
    'src/performance/occlusion_cull/scene_depth.c',
    'src/performance/script_checks/script_checks.c',
    'src/performance/bone_matrices/bone_matrices.c',
    'src/performance/bone_matrices/bone_matrix.c',
    'src/performance/sky_reflections/cube_age.c',
    'src/performance/sky_reflections/sky_reflections.c',
    'src/performance/texture_jobs/job_choice.c',
    'src/performance/texture_jobs/job_log.c',
    'src/performance/texture_jobs/job_pool.c',
    'src/performance/texture_jobs/light_job.c',
    'src/performance/texture_jobs/loader_jobs.c',
    'src/performance/texture_jobs/options.c',
    'src/performance/texture_jobs/texture_jobs.c',
    'src/performance/parallel_draws/batches.c',
    'src/performance/parallel_draws/building.c',
    'src/performance/parallel_draws/effect.c',
    'src/performance/parallel_draws/effect_tables.c',
    'src/performance/parallel_draws/fork.c',
    'src/performance/parallel_draws/game_locks.c',
    'src/performance/parallel_draws/game_renderer.c',
    'src/performance/parallel_draws/left_loads.c',
    'src/performance/parallel_draws/lock_cost.c',
    'src/performance/parallel_draws/offscreen.c',
    'src/performance/parallel_draws/options.c',
    'src/performance/parallel_draws/parallel_draws.c',
    'src/performance/parallel_draws/pass_census.c',
    'src/performance/parallel_draws/pass_pieces.c',
    'src/performance/parallel_draws/readiness.c',
    'src/performance/parallel_draws/record_cost.c',
    'src/performance/parallel_draws/recordable.c',
    'src/performance/parallel_draws/recorders.c',
    'src/performance/parallel_draws/render_queue.c',
    'src/performance/parallel_draws/renderer_copy.c',
    'src/performance/parallel_draws/ring_plan.c',
    'src/performance/parallel_draws/router.c',
    'src/performance/parallel_draws/state_lookup.c',
    'src/performance/parallel_draws/state_maps.c',
    'src/performance/parallel_draws/terrain.c',
    'src/performance/parallel_draws/view_array.c',
    'src/performance/parallel_draws/work_plan.c',
    'src/performance/pose_cull/distance_poses.c',
    'src/performance/pose_cull/face_turns.c',
    'src/performance/pose_cull/far_faces.c',
    'src/performance/pose_cull/game_model.c',
    'src/performance/pose_cull/ground_heights.c',
    'src/performance/pose_cull/ground_memory.c',
    'src/performance/pose_cull/model_set.c',
    'src/performance/pose_cull/options.c',
    'src/performance/pose_cull/pose_cull.c',
    'src/performance/pose_cull/unseen_characters.c',
    'src/performance/pose_cull/unseen_props.c',
)

# src/startup.c: the startup order: DXVK, the shipped features, then mods. The one file that uses both
# core and the lists of features.
startup_sources = files('src/startup.c')

# the VERSION.dll stand-in (src/proxy/): DllMain plus one forwarding wrapper per VERSION.dll export
proxy_sources = files(
    'src/proxy/dllmain.c',
    'src/proxy/version_proxy.c'
)

# --------------------------------------------------------------
# ---------------- MinHook (third party) -----------------------
# --------------------------------------------------------------
minhook_inc = include_directories('libs/minhook/include')
minhook = static_library(
    'minhook',
    files(
        'libs/minhook/src/buffer.c',
        'libs/minhook/src/hook.c',
        'libs/minhook/src/trampoline.c',
        'libs/minhook/src/hde/hde64.c'
    ),
    include_directories : minhook_inc,
    c_args : ['-Wno-missing-prototypes'],
    override_options : ['warning_level=0', 'werror=false']
)

# --------------------------------------------------------------
# -------------------------- Loader ----------------------------
# --------------------------------------------------------------
# This is the DLL that is dropped next to WildStar64.exe as VERSION.dll
loader_args = [
    '-static-libgcc',
    '-Wl,--kill-at',
    '-Wl,--no-insert-timestamp', # no PE timestamp: rebuilds match
    '-Wl,--strip-debug' # MinGW's libraries bring debug info of their own (300 KB of it on Ubuntu); the symbols stay
]
shared_library(
    'version', utils_sources, platform_sources, core_sources, feature_sources, fixes_sources, gameplay_sources,
    performance_sources, graphics_sources,
    startup_sources, proxy_sources,
    name_prefix : '',
    include_directories : minhook_inc,
    link_with : minhook,
    vs_module_defs : 'src/proxy/version.def',
    link_args : loader_args
)

# --------------------------------------------------------------
# ----------------------- Example Mods -------------------------
# --------------------------------------------------------------
example_mod = shared_library(
    'example_trace_c', 'examples/example_trace_c/example_trace_c.c',
    name_prefix : '',
    link_args : ['-static-libgcc']
)

# the C++ example needs a C++ compiler (x86_64-w64-mingw32-g++); skipped without one
if have_cpp
    shared_library(
        'example_trace_cpp', 'examples/example_trace_cpp/example_trace_cpp.cpp',
        name_prefix : '',
        link_args : ['-static-libgcc', '-static-libstdc++']
    )
endif

# --------------------------------------------------------------
# --------------------------- Tests ----------------------------
# --------------------------------------------------------------
# the unit tests, the layering check, and the Wine test: see tests/meson.build
subdir('tests')
