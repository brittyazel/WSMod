# tests/meson.build - the tests: host unit tests, the layering check, and the Wine integration test
#
# Included from the top-level meson.build with subdir('tests'), after the loader and the example mods: it uses their
# source lists (utils_sources, platform_sources, ...), MinHook, and example_mod.
#
# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

#   meson test -C buildDir --suite host    unit tests of the host-testable core and feature modules, with ASan/UBSan
#   meson test -C buildDir --suite wine    proxy + entry hook + mod hook, then settings and features, under Wine

# host unit tests: built for the build machine, with sanitizers. All of src/utils/ plus the core and feature modules
# that never call into src/platform/ can be built this way; the rest are covered by the Wine test below. tests/
# mirrors src/: the tests of src/<path>/<module>.c are in tests/<path>/test_<module>.c. Each is a program of its own,
# linked with the modules it tests (an options test also with what options.c uses) and test_common. One program per
# module, so a sanitizer stopping at a bug stops only that module's tests, and a module that starts to need another
# fails to link until its entry lists it. Run one with: meson test -C buildDir <name>, e.g. ssao/rounds
# src/, which the modules' paths below start from
src = meson.project_source_root() / 'src'
test_inc = include_directories('../src', '.')
sanitize = ['-fsanitize=address,undefined']

# src/utils/ and the test support, compiled once for every test: a static library, so a test takes from it only the
# objects it uses
test_common = static_library(
    'test_common', utils_sources,
    files('support/check.c', 'support/options_check.c', 'support/stand_in_hooks.c', 'support/stand_in_log.c',
          'support/stand_in_memory.c', 'support/stand_in_switch.c'),
    include_directories : test_inc,
    native : true,
    c_args : sanitize
)
host_tests = [
    # [name, the test, the modules it tests]
    ['utils/array', 'utils/test_array.c', []],
    ['utils/body_box', 'utils/test_body_box.c', []],
    ['utils/byte_pattern', 'utils/test_byte_pattern.c', []],
    ['utils/cmdline', 'utils/test_cmdline.c', []],
    ['utils/copy_age', 'utils/test_copy_age.c', []],
    ['utils/dxbc', 'utils/test_dxbc.c', []],
    ['utils/ini', 'utils/test_ini.c', []],
    ['utils/interval', 'utils/test_interval.c', []],
    ['utils/shader_code', 'utils/test_shader_code.c', []],
    ['utils/shader_scan', 'utils/test_shader_scan.c', []],
    ['utils/shadow_reach', 'utils/test_shadow_reach.c', []],
    ['utils/text', 'utils/test_text.c', []],
    ['utils/version', 'utils/test_version.c', []],
    ['platform/memory', 'platform/test_memory.c', []],
    ['core/job_system', 'core/test_job_system.c', files(src / 'core/job_system.c')],
    ['core/mod_names', 'core/test_mod_names.c', files(src / 'core/mod_names.c')],
    ['core/settings_update', 'core/test_settings_update.c', files(src / 'core/settings_update.c')],
    ['args_fixer/strip_program_name', 'features/args_fixer/test_strip_program_name.c',
     files(src / 'features/args_fixer/strip_program_name.c')],
    ['patch_times/patch_times', 'features/patch_times/test_patch_times.c',
     files(src / 'features/patch_times/patch_times.c')],
    ['custom_server/cmdline_supply', 'features/custom_server/test_cmdline_supply.c',
     files(src / 'features/custom_server/cmdline_supply.c')],
    ['custom_server/language', 'features/custom_server/test_language.c',
     files(src / 'features/custom_server/language.c')],
    ['custom_server/options', 'features/custom_server/test_options.c',
     files(src / 'features/custom_server/options.c')],
    ['custom_server/addresses', 'features/custom_server/test_addresses.c',
     files(src / 'features/custom_server/addresses.c')],
    ['custom_server/game_addresses', 'features/custom_server/test_game_addresses.c',
     files(src / 'features/custom_server/game_addresses.c')],
    ['event_tracer/event_format', 'features/event_tracer/test_event_format.c',
     files(src / 'features/event_tracer/event_format.c')],
    ['event_tracer/options', 'features/event_tracer/test_options.c',
     files(src / 'features/event_tracer/options.c')],
    ['frame_probe/frame_record', 'features/frame_probe/test_frame_record.c',
     files(src / 'features/frame_probe/frame_record.c')],
    ['frame_probe/object_ids', 'features/frame_probe/test_object_ids.c',
     files(src / 'features/frame_probe/object_ids.c')],
    ['frame_probe/options', 'features/frame_probe/test_options.c',
     files(src / 'features/frame_probe/options.c')],
    ['job_workers/options', 'performance/job_workers/test_options.c',
     files(src / 'performance/job_workers/options.c', src / 'core/job_system.c')],
    ['message_injector/message_patch', 'features/message_injector/test_message_patch.c',
     files(src / 'features/message_injector/message_patch.c')],
    ['message_injector/options', 'features/message_injector/test_options.c',
     files(src / 'features/message_injector/options.c',
           src / 'features/message_injector/message_patch.c')],
    ['packet_log/number_list', 'features/packet_log/test_number_list.c',
     files(src / 'features/packet_log/number_list.c')],
    ['packet_log/packed_world', 'features/packet_log/test_packed_world.c',
     files(src / 'features/packet_log/packed_world.c')],
    ['packet_log/options', 'features/packet_log/test_options.c',
     files(src / 'features/packet_log/options.c', src / 'features/packet_log/number_list.c')],
    ['occlusion_cull/grid_age', 'performance/occlusion_cull/test_grid_age.c',
     files(src / 'performance/occlusion_cull/grid_age.c')],
    ['occlusion_cull/occlusion_map', 'performance/occlusion_cull/test_occlusion_map.c',
     files(src / 'performance/occlusion_cull/occlusion_map.c')],
    ['occlusion_cull/options', 'performance/occlusion_cull/test_options.c',
     files(src / 'performance/occlusion_cull/options.c')],
    ['bone_matrices/bone_matrix', 'performance/bone_matrices/test_bone_matrix.c',
     files(src / 'performance/bone_matrices/bone_matrix.c')],
    ['sky_reflections/cube_age', 'performance/sky_reflections/test_cube_age.c',
     files(src / 'performance/sky_reflections/cube_age.c')],
    ['job_signals/signal_gate', 'performance/job_signals/test_signal_gate.c',
     files(src / 'performance/job_signals/signal_gate.c')],
    ['texture_jobs/job_choice', 'performance/texture_jobs/test_job_choice.c',
     files(src / 'performance/texture_jobs/job_choice.c')],
    ['texture_jobs/light_job', 'performance/texture_jobs/test_light_job.c',
     files(src / 'performance/texture_jobs/light_job.c')],
    ['texture_jobs/options', 'performance/texture_jobs/test_options.c',
     files(src / 'performance/texture_jobs/options.c')],
    ['cmaa2/fold', 'graphics/cmaa2/test_fold.c',
     files(src / 'graphics/cmaa2/fold.c')],
    ['cmaa2/fxaa_shaders', 'graphics/cmaa2/test_fxaa_shaders.c',
     files(src / 'graphics/cmaa2/fxaa_shaders.c')],
    ['cmaa2/view_motion', 'graphics/cmaa2/test_view_motion.c',
     files(src / 'graphics/cmaa2/view_motion.c')],
    ['parallel_draws/building', 'performance/parallel_draws/test_building.c',
     files(src / 'performance/parallel_draws/building.c')],
    ['parallel_draws/effect', 'performance/parallel_draws/test_effect.c',
     files(src / 'performance/parallel_draws/effect.c')],
    ['parallel_draws/left_loads', 'performance/parallel_draws/test_left_loads.c',
     files(src / 'performance/parallel_draws/left_loads.c')],
    ['parallel_draws/lock_cost', 'performance/parallel_draws/test_lock_cost.c',
     files(src / 'performance/parallel_draws/lock_cost.c')],
    ['parallel_draws/offscreen', 'performance/parallel_draws/test_offscreen.c',
     files(src / 'performance/parallel_draws/offscreen.c')],
    ['parallel_draws/options', 'performance/parallel_draws/test_options.c',
     files(src / 'performance/parallel_draws/options.c')],
    ['parallel_draws/ring_plan', 'performance/parallel_draws/test_ring_plan.c',
     files(src / 'performance/parallel_draws/ring_plan.c')],
    ['parallel_draws/state_lookup', 'performance/parallel_draws/test_state_lookup.c',
     files(src / 'performance/parallel_draws/state_lookup.c')],
    ['parallel_draws/view_array', 'performance/parallel_draws/test_view_array.c',
     files(src / 'performance/parallel_draws/view_array.c')],
    ['parallel_draws/work_plan', 'performance/parallel_draws/test_work_plan.c',
     files(src / 'performance/parallel_draws/work_plan.c')],
    ['pose_cull/face_turns', 'performance/pose_cull/test_face_turns.c',
     files(src / 'performance/pose_cull/face_turns.c')],
    ['pose_cull/ground_memory', 'performance/pose_cull/test_ground_memory.c',
     files(src / 'performance/pose_cull/ground_memory.c')],
    ['pose_cull/model_set', 'performance/pose_cull/test_model_set.c',
     files(src / 'performance/pose_cull/model_set.c')],
    ['pose_cull/options', 'performance/pose_cull/test_options.c',
     files(src / 'performance/pose_cull/options.c')],
    ['game/lighting_shaders', 'platform/game/test_lighting_shaders.c',
     files(src / 'platform/game/lighting_shaders.c', src / 'utils/dxbc.c')],
    ['game/loading_screen', 'platform/game/test_loading_screen.c', files(src / 'platform/game/loading_screen.c')],
    ['game/character_list', 'platform/game/test_character_list.c', files(src / 'platform/game/character_list.c')],
    ['game/picture_size', 'platform/game/test_picture_size.c', files(src / 'platform/game/picture_size.c')],
    ['game/world', 'platform/game/test_world.c', files(src / 'platform/game/world.c')],
    ['sender_tracer/options', 'features/sender_tracer/test_options.c',
     files(src / 'features/sender_tracer/options.c')],
    ['addon_sizes/addon_sizes', 'fixes/addon_sizes/test_addon_sizes.c',
     files(src / 'fixes/addon_sizes/addon_sizes.c')],
    ['asset_names/right_names', 'fixes/asset_names/test_right_names.c',
     files(src / 'fixes/asset_names/right_names.c', src / 'fixes/asset_names/names.c',
           src / 'fixes/asset_names/options.c')],
    ['flat_water/water_patch', 'fixes/flat_water/test_water_patch.c',
     files(src / 'fixes/flat_water/water_patch.c', src / 'utils/shader_rewrite.c')],
    ['item_icons/item_icons', 'fixes/item_icons/test_item_icons.c',
     files(src / 'fixes/item_icons/item_icons.c', src / 'fixes/item_icons/correct_icons.c',
           src / 'fixes/item_icons/close_match_icons.c', src / 'fixes/item_icons/icon_name.c')],
    ['steady_wind/wind_damping', 'fixes/steady_wind/test_wind_damping.c',
     files(src / 'fixes/steady_wind/wind_damping.c')],
    ['wide_map/wide_map', 'fixes/wide_map/test_wide_map.c', files(src / 'fixes/wide_map/wide_map.c')],
    ['autoloot/loot_pace', 'gameplay/autoloot/test_loot_pace.c', files(src / 'gameplay/autoloot/loot_pace.c')],
    ['autoloot/options', 'gameplay/autoloot/test_options.c', files(src / 'gameplay/autoloot/options.c')],
    ['autoloot/autoloot', 'gameplay/autoloot/test_autoloot.c',
     files(src / 'gameplay/autoloot/autoloot.c', src / 'gameplay/autoloot/loot_pace.c',
           src / 'gameplay/autoloot/options.c')],
    ['map_zoom/zoom_steps', 'gameplay/map_zoom/test_zoom_steps.c',
     files(src / 'gameplay/map_zoom/zoom_steps.c')],
    ['map_zoom/map_zoom', 'gameplay/map_zoom/test_map_zoom.c',
     files(src / 'gameplay/map_zoom/map_zoom.c', src / 'gameplay/map_zoom/zoom_steps.c')],
    ['sky_seams/box_edges', 'fixes/sky_seams/test_box_edges.c',
     files(src / 'fixes/sky_seams/box_edges.c')],
    ['sky_seams/sky_seams', 'fixes/sky_seams/test_sky_seams.c',
     files(src / 'fixes/sky_seams/sky_seams.c', src / 'fixes/sky_seams/box_edges.c',
           src / 'platform/game/model_points.c', src / 'platform/game/sky_models.c')],
    ['foliage/options', 'graphics/foliage/test_options.c',
     files(src / 'graphics/foliage/options.c')],
    ['foliage/kept_lists', 'graphics/foliage/test_kept_lists.c',
     files(src / 'graphics/foliage/kept_lists.c')],
    ['foliage/grass_lean', 'graphics/foliage/test_grass_lean.c',
     files(src / 'graphics/foliage/grass_lean.c')],
    ['foliage/plant_outline', 'graphics/foliage/test_plant_outline.c',
     files(src / 'graphics/foliage/plant_outline.c')],
    ['foliage/walls', 'graphics/foliage/test_walls.c',
     files(src / 'graphics/foliage/solid_shape.c', src / 'graphics/foliage/wall_sweep.c')],
    ['foliage/turned_plants', 'graphics/foliage/test_turned_plants.c',
     files(src / 'graphics/foliage/turned_plants.c')],
    ['light_probe/light_facts', 'features/light_probe/test_light_facts.c',
     files(src / 'features/light_probe/light_facts.c')],
    ['time_of_day/world_clock', 'features/time_of_day/test_world_clock.c',
     files(src / 'features/time_of_day/world_clock.c')],
    ['light_probe/options', 'features/light_probe/test_options.c',
     files(src / 'features/light_probe/options.c')],
    ['godrays/beam_height', 'graphics/godrays/test_beam_height.c',
     files(src / 'graphics/godrays/beam_height.c')],
    ['godrays/options', 'graphics/godrays/test_options.c',
     files(src / 'graphics/godrays/options.c')],
    ['utils/numbers', 'utils/test_numbers.c', files()],
    ['utils/bc1', 'utils/test_bc1.c',
     files(src / 'utils/bc1.c')],
    ['distance_render/ground_layer', 'graphics/distance_render/test_ground_layer.c',
     files(src / 'graphics/distance_render/ground_layer.c', src / 'platform/game/picture_file.c',
           src / 'utils/bc1.c')],
    ['distance_render/land_file', 'graphics/distance_render/test_land_file.c',
     files(src / 'graphics/distance_render/land_file.c', src / 'utils/bc1.c')],
    ['distance_render/haze', 'graphics/distance_render/test_haze.c',
     files(src / 'graphics/distance_render/haze.c')],
    ['distance_render/land_patches', 'graphics/distance_render/test_land_patches.c',
     files(src / 'graphics/distance_render/land_patches.c', src / 'utils/view_sides.c')],
    ['distance_render/land_ranges', 'graphics/distance_render/test_land_ranges.c',
     files(src / 'graphics/distance_render/land_ranges.c', src / 'platform/game/land_squares.c')],
    ['distance_render/land_pictures', 'graphics/distance_render/test_land_pictures.c',
     files(src / 'graphics/distance_render/land_pictures.c', src / 'utils/bc1.c')],
    ['distance_render/sea_map', 'graphics/distance_render/test_sea_map.c',
     files(src / 'graphics/distance_render/sea_map.c', src / 'platform/game/land_squares.c',
           src / 'utils/view_sides.c')],
    ['distance_render/late_squares', 'graphics/distance_render/test_late_squares.c',
     files(src / 'graphics/distance_render/late_squares.c')],
    ['game/object_arrival', 'platform/game/test_object_arrival.c',
     files(src / 'platform/game/object_arrival.c')],
    ['distance_render/object_reach', 'graphics/distance_render/test_object_reach.c',
     files(src / 'graphics/distance_render/object_reach.c', src / 'platform/game/object_arrival.c')],
    ['lod/model_shape', 'graphics/lod/test_model_shape.c',
     files(src / 'graphics/lod/model_shape.c', src / 'graphics/lod/model_file.c',
           src / 'graphics/lod/model_pose.c')],
    ['lod/building_shape', 'graphics/lod/test_building_shape.c',
     files(src / 'graphics/lod/building_shape.c', src / 'graphics/lod/model_shape.c',
           src / 'graphics/lod/model_file.c', src / 'graphics/lod/model_pose.c')],
    ['lod/placed_models', 'graphics/lod/test_placed_models.c',
     files(src / 'graphics/lod/placed_models.c', src / 'graphics/lod/object_types.c',
           src / 'platform/game/land_squares.c')],
    ['lod/outside_only', 'graphics/lod/test_outside_only.c',
     files(src / 'graphics/lod/outside_only.c')],
    ['lod/simple_shape', 'graphics/lod/test_simple_shape.c',
     files(src / 'graphics/lod/simple_shape.c')],
    ['lod/stand_in', 'graphics/lod/test_stand_in.c',
     files(src / 'platform/game/object_arrival.c', src / 'graphics/lod/stand_in.c', src / 'graphics/lod/forms.c',
           src / 'utils/view_sides.c')],
    ['lod/model_sizes', 'graphics/lod/test_model_sizes.c',
     files(src / 'graphics/lod/model_sizes.c')],
    ['lod/forms', 'graphics/lod/test_forms.c', files(src / 'graphics/lod/forms.c')],
    ['lod/kind_list', 'graphics/lod/test_kind_list.c',
     files(src / 'graphics/lod/kind_list.c', src / 'graphics/lod/forms.c')],
    ['game/ground_squares', 'platform/game/test_ground_squares.c',
     files(src / 'platform/game/ground_squares.c')],
    ['game/land_squares', 'platform/game/test_land_squares.c',
     files(src / 'platform/game/land_squares.c')],
    ['lighting/light_balance', 'graphics/lighting/test_light_balance.c',
     files(src / 'graphics/lighting/light_balance.c')],
    ['lighting/sky_suns', 'graphics/lighting/test_sky_suns.c',
     files(src / 'graphics/lighting/sky_suns.c', src / 'platform/game/sky_models.c',
           src / 'platform/game/sky_things.c')],
    ['lighting/hdr_look', 'graphics/lighting/test_hdr_look.c',
     files(src / 'graphics/lighting/hdr_look.c')],
    ['shaders', 'graphics/shaders/test_shaders.c',
     files('support/shader_run.c', src / 'graphics/lighting/options.c', src / 'graphics/lighting/hdr_look.c')],
    ['lighting/options', 'graphics/lighting/test_options.c',
     files(src / 'graphics/lighting/options.c')],
    ['handover', 'utils/test_handover.c',
     files(src / 'utils/handover.c')],
    ['game/sky_light', 'platform/game/test_sky_light.c',
     files(src / 'platform/game/sky_light.c', src / 'utils/handover.c')],
    ['skybox/orbit', 'graphics/skybox/test_orbit.c',
     files(src / 'graphics/skybox/orbit.c')],
    ['skybox/sky_orbits', 'graphics/skybox/test_sky_orbits.c',
     files(src / 'graphics/skybox/model_matrices.c', src / 'graphics/skybox/orbit.c',
           src / 'platform/game/sky_day.c',
           src / 'graphics/skybox/sky_orbits.c', src / 'graphics/skybox/sky_places.c',
           src / 'graphics/skybox/sun_disc.c', src / 'platform/game/sky_models.c',
           src / 'platform/game/sky_things.c')],
    ['skybox/model_matrices', 'graphics/skybox/test_model_matrices.c',
     files(src / 'graphics/skybox/model_matrices.c')],
    ['game/closing', 'platform/game/test_closing.c', files(src / 'platform/game/closing.c')],
    ['game/sky_things', 'platform/game/test_sky_things.c',
     files(src / 'platform/game/sky_models.c', src / 'platform/game/sky_things.c')],
    ['game/render_stage', 'platform/game/test_render_stage.c',
     files(src / 'platform/game/render_stage.c')],
    ['game/day_clock', 'platform/game/test_day_clock.c',
     files(src / 'platform/game/day_clock.c')],
    ['skybox/nebula', 'graphics/skybox/test_nebula.c',
     files(src / 'graphics/skybox/nebula.c')],
    ['skybox/ring_shape', 'graphics/skybox/test_ring_shape.c',
     files(src / 'graphics/skybox/ring_shape.c', src / 'platform/game/model_points.c',
           src / 'platform/game/sky_models.c')],
    ['game/sky_day', 'platform/game/test_sky_day.c',
     files(src / 'platform/game/sky_day.c')],
    ['skybox/sun_disc', 'graphics/skybox/test_sun_disc.c',
     files(src / 'graphics/skybox/sun_disc.c', src / 'platform/game/sky_models.c',
           src / 'platform/game/sky_things.c')],
    ['shadows/close_up', 'graphics/shadows/test_close_up.c',
     files(src / 'graphics/shadows/close_up.c')],
    ['shadows/sinking', 'graphics/shadows/test_sinking.c',
     files(src / 'graphics/shadows/sinking.c')],
    ['shadows/options', 'graphics/shadows/test_options.c',
     files(src / 'graphics/shadows/options.c')],
    ['shadows/pass_items', 'graphics/shadows/test_pass_items.c',
     files(src / 'graphics/shadows/pass_items.c')],
    ['shadows/reuse_rule', 'graphics/shadows/test_reuse_rule.c',
     files(src / 'graphics/shadows/reuse_rule.c')],
    ['ssao/options', 'graphics/ssao/test_options.c',
     files(src / 'graphics/ssao/options.c')],
    ['ssao/rounds', 'graphics/ssao/test_rounds.c',
     files(src / 'graphics/ssao/rounds.c')],
    ['terrain_detail/land_patch', 'graphics/terrain_detail/test_land_patch.c',
     files(src / 'graphics/terrain_detail/land_patch.c', src / 'utils/shader_rewrite.c')],
    ['terrain_detail/options', 'graphics/terrain_detail/test_options.c',
     files(src / 'graphics/terrain_detail/options.c')],
]
foreach t : host_tests
    test(t[0], executable(
             'test_' + t[0].replace('/', '_'), files(t[1]), t[2],
             include_directories : test_inc,
             link_with : test_common,
             native : true,
             c_args : sanitize,
             # -lm: close_up use sqrt; -pthread: job_signals/signal_gate's
             # threads
             link_args : sanitize + ['-lm', '-pthread']
         ),
         suite : 'host'
    )
endforeach

# The code of `lod` that several threads share, with ThreadSanitizer in place of the others, on as much of Windows as
# tests/support/windows has.
thread_sanitize = ['-fsanitize=thread', '-g']
test('lod/kinds', executable(
         'test_lod_kinds',
         files('graphics/lod/test_kinds.c', 'support/check.c', 'support/stand_in_log.c'),
         files(
             src / 'graphics/lod/building_shape.c', src / 'graphics/lod/forms.c', src / 'graphics/lod/kept_textures.c',
             src / 'graphics/lod/kind_list.c', src / 'graphics/lod/kinds.c', src / 'graphics/lod/model_file.c',
             src / 'graphics/lod/model_kind.c', src / 'graphics/lod/model_pose.c', src / 'graphics/lod/model_shape.c',
             src / 'graphics/lod/model_sizes.c', src / 'graphics/lod/models_ahead.c',
             src / 'graphics/lod/outside_only.c', src / 'graphics/lod/simple_shape.c',
             src / 'platform/game/object_arrival.c', src / 'graphics/lod/stand_in.c', src / 'utils/view_sides.c',
         ),
         include_directories : [include_directories('support/windows'), test_inc],
         native : true,
         c_args : thread_sanitize + ['-fshort-wchar', '-Wno-format'],
         link_args : thread_sanitize + ['-lm', '-pthread']
     ),
     suite : 'host',
     timeout : 90
)

# The threads that read the map, the same way.
test('game/map_squares', executable(
         'test_map_squares',
         files('platform/game/test_map_squares.c', 'support/check.c',
               'support/stand_in_log.c', 'support/stand_in_memory.c'),
         files(src / 'platform/game/map_squares.c', src / 'platform/game/land_squares.c'),
         include_directories : [include_directories('support/windows'), test_inc],
         native : true,
         c_args : thread_sanitize + ['-fshort-wchar', '-Wno-format'],
         link_args : thread_sanitize + ['-lm', '-pthread']
     ),
     suite : 'host'
)

# What of `lod` is around the player: its header has Direct3D's names, but it calls nothing of Windows.
test('lod/stand_ins', executable(
         'test_lod_stand_ins',
         files('graphics/lod/test_stand_ins.c', 'support/check.c'),
         files(src / 'graphics/lod/stand_ins.c', src / 'platform/game/object_arrival.c',
               src / 'graphics/lod/stand_in.c', src / 'graphics/lod/forms.c',
               src / 'utils/view_sides.c'),
         include_directories : [include_directories('support/windows'), test_inc],
         native : true,
         c_args : sanitize + ['-fshort-wchar'],
         link_args : sanitize + ['-lm']
     ),
     suite : 'host'
)

# The moon that `skybox` adds is named as the game names files, in letters of 16 bits.
test('skybox/added_moon', executable(
         'test_skybox_added_moon',
         files('graphics/skybox/test_added_moon.c', 'support/check.c', 'support/stand_in_log.c',
               'support/stand_in_memory.c'),
         files(src / 'graphics/skybox/added_moon.c', src / 'platform/game/sky_day.c',
               src / 'platform/game/sky_models.c', src / 'platform/game/sky_things.c'),
         include_directories : [include_directories('support/windows'), test_inc],
         native : true,
         c_args : sanitize + ['-fshort-wchar', '-Wno-format'],
         link_args : sanitize + ['-lm', '-pthread']
     ),
     suite : 'host'
)

# include/wsmod_api.h, the interface mods are written against, compiles as C17: mods need not be built as C23
test('include/wsmod_api', executable(
         'test_include_wsmod_api', files('include/test_wsmod_api.c'),
         native : true,
         override_options : ['c_std=c17']
     ),
     suite : 'host'
)

# the layering rules: utils, platform, and core stay independent of what is built on them; core never includes
# Windows headers or a feature; features stay separate from each other
test('layering', find_program('bash'),
     args : [files(meson.project_source_root() / 'scripts/check_layering.sh')],
     suite : 'host'
)

# no shared list with a fixed number of places has fewer than there are parts that take one
test('limits', find_program('bash'),
     args : [files(meson.project_source_root() / 'scripts/check_limits.sh')],
     suite : 'host'
)

# the compiled shaders: made from the .hlsl files, and the values those share with the C code, as they are now
test('shaders_up_to_date', find_program('python3'),
     args : [files(meson.project_source_root() / 'tools/build_shaders.py'), '--check'],
     suite : 'host'
)

# the proxy variant that targets probe.exe instead of the game
# renamed from 'version' to avoid colliding with the main loader target
test_version = shared_library(
    'test_version', utils_sources, platform_sources, core_sources, feature_sources, fixes_sources, gameplay_sources,
    performance_sources, graphics_sources,
    startup_sources, proxy_sources,
    name_prefix : '',
    include_directories : minhook_inc,
    link_with : minhook,
    vs_module_defs : src / 'proxy/version.def',
    c_args : ['-DWSMOD_TARGET_EXE="probe.exe"', '-DWSMOD_NO_DIALOGS'],
    link_args : loader_args,
    build_by_default : false
)

# the stand-in program the loader is injected into
probe = executable(
    'probe', 'wine/probe/probe.c',
    link_args : ['-lversion', '-lshell32'],
    build_by_default : false
)

# the test of parallel_draws' router: it writes x64 code and reads the TEB, so it is a program run_wine_test.sh runs
test_router = executable(
    'test_router', 'wine/router/test_router.c', 'support/check.c', 'support/stand_in_log.c',
    files(src / 'performance/parallel_draws/router.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of the shared D3D11 hooks, on a stand-in Direct3D it exports itself (no graphics card needed)
test_d3d11_hooks = executable(
    'test_d3d11_hooks', 'wine/d3d11_hooks/test_d3d11_hooks.c', 'support/check.c', 'support/stand_in_log.c',
    files(src / 'platform/com.c', src / 'platform/d3d11/hooks.c', src / 'platform/d3d11/hooks/call_hooks.c',
          src / 'platform/d3d11/hooks/create_hooks.c', src / 'platform/d3d11/hooks/draw_hooks.c',
          src / 'platform/d3d11/hooks/frame_hook.c', src / 'platform/d3d11/hooks/hook_cost.c',
          src / 'platform/d3d11/hooks/recorded_hooks.c', src / 'platform/d3d11/predication.c',
          src / 'platform/hook.c'),
    include_directories : [test_inc, minhook_inc],
    link_with : minhook,
    build_by_default : false
)

# the test of which characters pose_cull leaves out, on stand-ins for the game's functions
test_pose_cull = executable(
    'test_pose_cull', 'wine/pose_cull/test_pose_cull.c', 'support/check.c',
    'support/stand_in_log.c', 'support/stand_in_hooks.c',
    files(src / 'performance/pose_cull/distance_poses.c', src / 'performance/pose_cull/face_turns.c',
          src / 'performance/pose_cull/far_faces.c', src / 'performance/pose_cull/game_model.c',
          src / 'performance/pose_cull/ground_heights.c', src / 'performance/pose_cull/ground_memory.c',
          src / 'performance/pose_cull/model_set.c', src / 'performance/pose_cull/options.c',
          src / 'performance/pose_cull/pose_cull.c', src / 'performance/pose_cull/unseen_characters.c',
          src / 'performance/pose_cull/unseen_props.c', src / 'platform/game/character_list.c', src / 'platform/game/outdoor_light.c',
          src / 'platform/game/scene_view.c', src / 'platform/game/world.c', src / 'utils/ini.c',
          src / 'utils/interval.c', src / 'utils/body_box.c', src / 'utils/shadow_reach.c', src / 'utils/text.c',
          src / 'utils/view_sides.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of the shared say over what is in the scene's view, and of the characters and rooms occlusion_cull leaves out of it
test_scene_view = executable(
    'test_scene_view', 'wine/scene_view/test_scene_view.c', 'support/check.c',
    'support/stand_in_log.c', 'support/stand_in_switch.c',
    files(src / 'performance/occlusion_cull/hidden_characters.c', src / 'performance/occlusion_cull/hidden_rooms.c',
          src / 'platform/game/character_list.c', src / 'platform/game/outdoor_light.c',
          src / 'platform/game/scene_view.c', src / 'platform/game/world.c',
          src / 'utils/body_box.c', src / 'utils/shadow_reach.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of when shadows leaves the blob shadows' draws out
test_blob_draws = executable(
    'test_blob_draws', 'wine/blob_draws/test_blob_draws.c', 'support/check.c',
    'support/stand_in_log.c', 'support/stand_in_switch.c',
    files(src / 'graphics/shadows/blob_draws.c', src / 'graphics/shadows/shadow_switch.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of which of the game's lights lighting's hooks change
test_game_lights = executable(
    'test_game_lights', 'wine/game_lights/test_game_lights.c', 'support/check.c',
    'support/stand_in_log.c', 'support/stand_in_memory.c',
    files(src / 'graphics/lighting/game_lights.c', src / 'graphics/lighting/light_balance.c',
          src / 'graphics/lighting/world_skies.c', src / 'graphics/lighting/sky_suns.c',
          src / 'platform/game/sky_day.c',
          src / 'platform/game/sky_models.c', src / 'platform/game/sky_set.c',
          src / 'platform/game/sky_things.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of the files that switch things on while the game runs
test_file_switches = executable(
    'test_file_switches', 'wine/file_switches/test_file_switches.c', 'support/check.c', 'support/stand_in_log.c',
    files(src / 'platform/files.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of asset_names' hooks, on a stand-in for the game's files
test_asset_names = executable(
    'test_asset_names', 'wine/asset_names/test_asset_names.c', 'support/check.c', 'support/stand_in_log.c',
    files(src / 'fixes/asset_names/asset_names.c', src / 'fixes/asset_names/names.c',
          src / 'fixes/asset_names/options.c', src / 'fixes/asset_names/right_names.c', src / 'utils/ini.c',
          src / 'utils/text.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of the numbers foliage writes into the game's code, of its off switch, the densities kept, the plants turned,
# the grass raised, and the plants left out that come out of a wall
test_square_limits = executable(
    'test_square_limits', 'wine/square_limits/test_square_limits.c', 'support/check.c',
    'support/stand_in_log.c', 'support/stand_in_switch.c',
    files(src / 'graphics/foliage/square_limits.c', src / 'graphics/foliage/kept_sets.c',
          src / 'graphics/foliage/kept_lists.c', src / 'graphics/foliage/turned_plants.c',
          src / 'graphics/foliage/square_job.c', src / 'graphics/foliage/solid_things.c',
          src / 'graphics/foliage/placed_plants.c', src / 'graphics/foliage/grass_lean.c',
          src / 'graphics/foliage/wall_guard.c', src / 'graphics/foliage/wall_sweep.c',
          src / 'graphics/foliage/solid_shape.c', src / 'graphics/foliage/plant_outline.c',
          src / 'graphics/foliage/square_log.c', src / 'platform/clock.c', src / 'utils/interval.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of how occlusion_cull asks the renderer for the scene's depth buffer, on a stand-in for it
test_scene_depth = executable(
    'test_scene_depth', 'wine/scene_depth/test_scene_depth.c', 'support/check.c',
    files(src / 'performance/occlusion_cull/scene_depth.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of occlusion_cull as a whole, from the depth captured to what is left out, on stand-ins for the game and
# Direct3D
test_occlusion_cull = executable(
    'test_occlusion_cull', 'wine/occlusion_cull/test_occlusion_cull.c', 'support/check.c',
    'support/stand_in_log.c', 'support/stand_in_switch.c',
    files(src / 'performance/occlusion_cull/depth_readback.c', src / 'performance/occlusion_cull/grid_age.c',
          src / 'performance/occlusion_cull/hidden_characters.c', src / 'performance/occlusion_cull/hidden_rooms.c',
          src / 'performance/occlusion_cull/occlusion_cull.c', src / 'performance/occlusion_cull/occlusion_map.c',
          src / 'performance/occlusion_cull/options.c', src / 'platform/clock.c',
          src / 'platform/game/character_list.c', src / 'utils/body_box.c', src / 'utils/ini.c',
          src / 'utils/interval.c', src / 'utils/text.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of who draws a pass of the render queue, and of lists that must not be sorted
test_pass_run = executable(
    'test_pass_run', 'wine/pass_run/test_pass_run.c', 'support/check.c', 'support/stand_in_log.c',
    files(src / 'platform/game/pass_run.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of what a graphics card says of its memory, on a stand-in Direct3D
test_video_memory = executable(
    'test_video_memory', 'wine/video_memory/test_video_memory.c', 'support/check.c',
    files(src / 'platform/d3d11/video_memory.c', src / 'platform/com.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of the copy of the lighting's G-buffer texture, on a stand-in Direct3D
test_lighting_gbuffer = executable(
    'test_lighting_gbuffer', 'wine/lighting_gbuffer/test_lighting_gbuffer.c', 'support/check.c',
    'support/stand_in_log.c',
    files(src / 'platform/d3d11/lighting_gbuffer.c', src / 'platform/d3d11/textures.c', src / 'utils/copy_age.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of what the shadow filter's passes have bound, on a stand-in Direct3D
test_shadow_filter = executable(
    'test_shadow_filter', 'wine/shadow_filter/test_shadow_filter.c', 'support/check.c', 'support/stand_in_log.c',
    files(src / 'graphics/shadows/shadow_filter.c', src / 'platform/d3d11/lighting_draw.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of who is drawn into which shadow map and when those around the player are used, on stand-ins for the game and
# Direct3D
test_shadow_pass = executable(
    'test_shadow_pass', 'wine/shadow_pass/test_shadow_pass.c', 'support/check.c', 'support/stand_in_log.c',
    files(src / 'graphics/shadows/close_up.c', src / 'graphics/shadows/near_casters.c',
          src / 'graphics/shadows/near_draws.c', src / 'graphics/shadows/near_maps.c',
          src / 'graphics/shadows/pass_items.c', src / 'graphics/shadows/shadow_pass.c',
          src / 'graphics/shadows/sinking.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of what the godrays' passes read and when they run, on a stand-in Direct3D
test_beam_passes = executable(
    'test_beam_passes', 'wine/beam_passes/test_beam_passes.c', 'support/check.c', 'support/stand_in_log.c',
    files(src / 'graphics/godrays/beam_passes.c', src / 'platform/d3d11/lighting_draw.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of what cmaa2's steps read and write, on a stand-in Direct3D
test_cmaa2_passes = executable(
    'test_cmaa2_passes', 'wine/cmaa2_passes/test_cmaa2_passes.c', 'support/check.c', 'support/stand_in_log.c',
    files(src / 'graphics/cmaa2/cmaa2_passes.c', src / 'graphics/cmaa2/fold.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of when lighting copies what glows by itself, on a stand-in Direct3D
test_surface_glow = executable(
    'test_surface_glow', 'wine/surface_glow/test_surface_glow.c', 'support/check.c', 'support/stand_in_log.c',
    'support/stand_in_switch.c',
    files(src / 'graphics/lighting/surface_glow.c', src / 'platform/game/picture_size.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of what game/clouds reads of the game's clouds, on a stand-in Direct3D
test_clouds = executable(
    'test_clouds', 'wine/clouds/test_clouds.c', 'support/check.c', 'support/stand_in_log.c',
    files(src / 'platform/game/clouds.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of how lighting shows frames in HDR, on a stand-in Direct3D and monitor
test_hdr_output = executable(
    'test_hdr_output', 'wine/hdr_output/test_hdr_output.c', 'wine/hdr_output/test_hdr_windows.c', 'support/check.c',
    'support/stand_in_log.c',
    files(src / 'graphics/lighting/hdr_output.c', src / 'graphics/lighting/hdr_look.c',
          src / 'graphics/lighting/hdr_swap_chain.c', src / 'graphics/lighting/hdr_windows.c', src / 'platform/com.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of which frame cmaa2 mixes into which, on a stand-in Direct3D
test_last_frame = executable(
    'test_last_frame', 'wine/last_frame/test_last_frame.c', 'support/check.c', 'support/stand_in_log.c',
    files(src / 'graphics/cmaa2/last_frame.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of how solid distance_render has things, for the camera and in the shadow map
test_object_list = executable(
    'test_object_list', 'wine/object_list/test_object_list.c', 'support/check.c', 'support/stand_in_log.c',
    files(src / 'graphics/distance_render/object_list.c', src / 'graphics/distance_render/object_reach.c',
          src / 'graphics/distance_render/late_squares.c', src / 'platform/game/ground_squares.c',
          src / 'platform/game/object_arrival.c',
          src / 'platform/clock.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of what the far sea has on the game's list, and of its marks, on a stand-in game and Direct3D
test_far_sea = executable(
    'test_far_sea', 'wine/far_sea/test_far_sea.c', 'support/check.c', 'support/stand_in_log.c',
    files(src / 'graphics/distance_render/far_sea.c', src / 'graphics/distance_render/far_camera.c',
          src / 'graphics/distance_render/sea_drawing.c', src / 'graphics/distance_render/sea_map.c',
          src / 'graphics/distance_render/sea_squares.c', src / 'platform/game/ground_squares.c',
          src / 'platform/game/land_squares.c', src / 'utils/view_sides.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of job_workers as a whole, on stand-ins for the game's job system
test_job_workers = executable(
    'test_job_workers', 'wine/job_workers/test_job_workers.c', 'support/check.c',
    'support/stand_in_log.c', 'support/stand_in_switch.c', 'support/options_check.c',
    files(src / 'performance/job_workers/job_workers.c', src / 'performance/job_workers/level_dispatch.c',
          src / 'performance/job_workers/main_help.c', src / 'performance/job_workers/options.c',
          src / 'performance/job_workers/square_sorts.c', src / 'performance/job_workers/work_log.c',
          src / 'core/job_system.c', src / 'platform/clock.c',
          src / 'utils/ini.c', src / 'utils/interval.c', src / 'utils/text.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of job_signals as a whole, on stand-ins for the game's events and jobs
test_job_signals = executable(
    'test_job_signals', 'wine/job_signals/test_job_signals.c', 'support/check.c',
    'support/stand_in_log.c', 'support/stand_in_hooks.c',
    files(src / 'performance/job_signals/job_signals.c', src / 'performance/job_signals/signal_gate.c',
          src / 'platform/address_wait.c', src / 'platform/clock.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of script_checks as a whole, on stand-ins for the game's script states and its check
test_script_checks = executable(
    'test_script_checks', 'wine/script_checks/test_script_checks.c', 'support/check.c', 'support/stand_in_log.c',
    files(src / 'performance/script_checks/script_checks.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of texture_jobs as a whole, on stand-ins for the game's texture loader and job system
test_texture_jobs = executable(
    'test_texture_jobs', 'wine/texture_jobs/test_texture_jobs.c', 'support/check.c',
    'support/stand_in_log.c', 'support/stand_in_hooks.c', 'support/options_check.c',
    files(src / 'performance/texture_jobs/job_choice.c', src / 'performance/texture_jobs/job_log.c',
          src / 'performance/texture_jobs/job_pool.c', src / 'performance/texture_jobs/light_job.c',
          src / 'performance/texture_jobs/loader_jobs.c', src / 'performance/texture_jobs/options.c',
          src / 'performance/texture_jobs/texture_jobs.c', src / 'core/job_system.c',
          src / 'platform/address_wait.c', src / 'utils/ini.c', src / 'utils/text.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of the limits that the game's web requests get, on a stand-in for winhttp
test_request_limit = executable(
    'test_request_limit', 'wine/request_limit/test_request_limit.c', 'support/check.c', 'support/stand_in_log.c',
    files(src / 'features/custom_server/request_limit.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of the reports of the game's errors, sent by a thread to a server of the test's own
test_report_sender = executable(
    'test_report_sender', 'wine/report_sender/test_report_sender.c', 'support/check.c', 'support/stand_in_log.c',
    files(src / 'features/custom_server/report_sender.c', src / 'platform/clock.c'),
    include_directories : test_inc,
    dependencies : [meson.get_compiler('c').find_library('ws2_32'), meson.get_compiler('c').find_library('winhttp')],
    build_by_default : false
)

# the test of when distance_render changes the distance, on stand-ins for its parts and the game
test_distance_render = executable(
    'test_distance_render', 'wine/distance_render/test_distance_render.c', 'support/check.c',
    'support/stand_in_log.c', 'support/stand_in_switch.c',
    files(src / 'graphics/distance_render/distance_render.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of when godrays has beams, on stand-ins for its passes and the game
test_godrays = executable(
    'test_godrays', 'wine/godrays/test_godrays.c', 'support/check.c',
    'support/stand_in_log.c', 'support/stand_in_switch.c',
    files(src / 'graphics/godrays/godrays.c', src / 'graphics/godrays/beam_height.c',
          src / 'graphics/godrays/options.c', src / 'utils/ini.c', src / 'utils/text.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of when ssao works the occlusion out and where it puts it, on stand-ins for its passes and the game
test_ssao = executable(
    'test_ssao', 'wine/ssao/test_ssao.c', 'support/check.c', 'support/stand_in_log.c', 'support/stand_in_switch.c',
    files(src / 'graphics/ssao/ssao.c', src / 'graphics/ssao/rounds.c', src / 'graphics/ssao/options.c',
          src / 'utils/ini.c', src / 'utils/text.c', src / 'utils/interval.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of the game's predicate taken off its context, on a stand-in one
test_predication = executable(
    'test_predication', 'wine/predication/test_predication.c', 'support/check.c',
    files(src / 'platform/d3d11/predication.c'),
    include_directories : test_inc,
    build_by_default : false
)

# the test of which draws terrain_detail gives its shader, on stand-in ones
test_terrain_detail = executable(
    'test_terrain_detail', 'wine/terrain_detail/test_terrain_detail.c', 'support/check.c',
    'support/stand_in_log.c', 'support/stand_in_switch.c',
    files(src / 'graphics/terrain_detail/terrain_detail.c',
          src / 'graphics/terrain_detail/land_patch.c', src / 'graphics/terrain_detail/options.c',
          src / 'utils/dxbc.c', src / 'utils/shader_code.c', src / 'utils/shader_rewrite.c', src / 'utils/ini.c', src / 'utils/text.c'),
    include_directories : test_inc,
    build_by_default : false
)

wine = find_program('wine', required : get_option('wine_test')) # -Dwine_test=enabled makes it required
if wine.found()
    test(
        'wine', find_program('wine/run_wine_test.sh'),
        args : [probe, test_version, example_mod, meson.current_build_dir() / 'wine_work', test_router,
                test_d3d11_hooks, test_pose_cull, test_scene_view, test_blob_draws, test_predication, test_pass_run, test_lighting_gbuffer,
                test_shadow_filter, test_square_limits, test_scene_depth,
                   test_asset_names, test_game_lights, test_beam_passes, test_file_switches,
                test_cmaa2_passes, test_shadow_pass, test_last_frame, test_object_list, test_godrays, test_ssao,
                test_terrain_detail, test_job_workers, test_far_sea, test_texture_jobs,
                test_job_signals, test_occlusion_cull, test_script_checks, test_video_memory,
                test_distance_render, test_request_limit, test_report_sender, test_hdr_output, test_surface_glow,
                test_clouds],
        depends : [probe, test_version, example_mod, test_router, test_d3d11_hooks, test_pose_cull,
                   test_scene_view, test_blob_draws, test_predication, test_pass_run, test_lighting_gbuffer,
                   test_shadow_filter, test_square_limits, test_scene_depth,
                   test_asset_names, test_game_lights, test_beam_passes, test_file_switches,
                test_cmaa2_passes, test_shadow_pass, test_last_frame, test_object_list, test_godrays, test_ssao,
                test_terrain_detail, test_job_workers, test_far_sea, test_texture_jobs,
                test_job_signals, test_occlusion_cull, test_script_checks, test_video_memory,
                test_distance_render, test_request_limit, test_report_sender, test_hdr_output, test_surface_glow,
                test_clouds],
        suite : 'wine', is_parallel : false, timeout : 300
    )
endif
