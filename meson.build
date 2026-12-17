# meson.build - build definition for WSMod
#
# Cross-compiles the loader (a VERSION.dll proxy) for 64-bit Windows with MinGW-w64, and builds
# the host-side unit tests natively. See the README for the commands.
#
# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

project(
    'wsmod', 'c',
    version : '0.1.5',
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

# src/platform/: the raw, dangerous base. Everything that touches Windows, the game image, memory
# or hooks lives here and exposes a small checked API to the rest of the loader.
platform_sources = files(
    'src/platform/d3d11_hooks.c',
    'src/platform/dll.c',
    'src/platform/encoding.c',
    'src/platform/files.c',
    'src/platform/game_command_line.c',
    'src/platform/game_image.c',
    'src/platform/game_messages.c',
    'src/platform/hook.c',
    'src/platform/log.c',
    'src/platform/memory.c',
    'src/platform/process.c',
    'src/platform/stack_trace.c'
)

# src/utils/: small generic helpers. They depend on nothing else in the project, so they build and test
# natively and any other layer may use them.
utils_sources = files(
    'src/utils/byte_pattern.c',
    'src/utils/cmdline.c',
    'src/utils/ini.c',
    'src/utils/text.c'
)

# src/core/: the machinery: patch engine, manifest parser, mod loader. Built only on utils and the platform
# API; it never names a feature.
core_sources = files(
    'src/core/command_line.c',
    'src/core/manifest.c',
    'src/core/mod_loader.c',
    'src/core/patch.c',
    'src/core/settings.c'
)

# src/features/: individual features (fixes and enhancements), each in its own folder, built on core, platform and utils.
# registry.c is the one place that lists them all.
feature_sources = files(
    'src/features/registry.c',
    'src/features/args_fixer/args_fixer.c',
    'src/features/args_fixer/strip_program_name.c',
    'src/features/custom_server/cmdline_supply.c',
    'src/features/custom_server/custom_server.c',
    'src/features/custom_server/options.c',
    'src/features/event_tracer/event_format.c',
    'src/features/event_tracer/options.c',
    'src/features/event_tracer/event_tracer.c',
    'src/features/frame_probe/options.c',
    'src/features/frame_probe/frame_probe.c',
    'src/features/frame_probe/frame_record.c',
    'src/features/frame_probe/object_ids.c',
    'src/features/ssao/lighting_shaders.c',
    'src/features/ssao/options.c',
    'src/features/ssao/rounds.c',
    'src/features/ssao/ssao.c',
    'src/features/message_injector/options.c',
    'src/features/message_injector/message_injector.c',
    'src/features/message_injector/message_patch.c',
    'src/features/packet_log/number_list.c',
    'src/features/packet_log/options.c',
    'src/features/packet_log/packed_world.c',
    'src/features/packet_log/packet_log.c',
    'src/features/packet_probe/options.c',
    'src/features/packet_probe/packet_probe.c',
    'src/features/sender_tracer/options.c',
    'src/features/sender_tracer/sender_tracer.c',
    'src/features/shadows/shader_scan.c',
    'src/features/shadows/shadow_zoom.c',
    'src/features/shadows/near_characters.c',
    'src/features/shadows/blob_shadow.c',
    'src/features/shadows/options.c',
    'src/features/shadows/shadows.c',
    'src/features/stack_dump/object_dump.c',
    'src/features/stack_dump/stack_dump.c',
    'src/features/url_mapper/options.c',
    'src/features/url_mapper/url_mapper.c',
    'src/features/winhttp_timeout/options.c',
    'src/features/winhttp_timeout/winhttp_timeout.c'
)

# src/startup.c: the startup order: the shipped features, then patches, then mods. The one file that uses both
# core and the list of features.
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
loader_args = ['-static-libgcc', '-Wl,--kill-at']
shared_library(
    'version', utils_sources, platform_sources, core_sources, feature_sources, startup_sources, proxy_sources,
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
#   meson test -C buildDir --suite host    unit tests of the host-testable core and feature modules, with ASan/UBSan
#   meson test -C buildDir --suite wine    proxy + entry hook + patch + hook under Wine

# host unit tests: built for the build machine, with sanitizers. All of src/utils/ plus the core and feature modules
# that never call into src/platform/ can be built this way; the rest are covered by the Wine test below.
host_testable_sources = files(
    'src/core/manifest.c',
    'src/features/args_fixer/strip_program_name.c',
    'src/features/custom_server/cmdline_supply.c',
    'src/features/custom_server/options.c',
    'src/features/event_tracer/event_format.c',
    'src/features/event_tracer/options.c',
    'src/features/frame_probe/frame_record.c',
    'src/features/frame_probe/object_ids.c',
    'src/features/frame_probe/options.c',
    'src/features/message_injector/message_patch.c',
    'src/features/message_injector/options.c',
    'src/features/packet_log/number_list.c',
    'src/features/packet_log/options.c',
    'src/features/packet_log/packed_world.c',
    'src/features/packet_probe/options.c',
    'src/features/sender_tracer/options.c',
    'src/features/shadows/blob_shadow.c',
    'src/features/shadows/near_characters.c',
    'src/features/shadows/options.c',
    'src/features/shadows/shader_scan.c',
    'src/features/shadows/shadow_zoom.c',
    'src/features/ssao/lighting_shaders.c',
    'src/features/ssao/options.c',
    'src/features/ssao/rounds.c',
    'src/features/url_mapper/options.c',
    'src/features/winhttp_timeout/options.c'
)
sanitize = ['-fsanitize=address,undefined']
test_core = executable(
    'test_core', files('tests/test_core.c'), utils_sources, host_testable_sources,
    native : true,
    c_args : sanitize,
    link_args : sanitize + ['-lm'] # shadow_zoom uses sqrtf
)
test('unit', test_core, suite : 'host')

# the layering rules: utils, platform and core stay independent of what is built on them; core never includes
# Windows headers or a feature; features stay separate from each other
test('layering', find_program('bash'),
     args : [files('scripts/check_layering.sh')],
     suite : 'host'
)

# the proxy variant that targets probe.exe instead of the game
# renamed from 'version' to avoid colliding with the main loader target
test_version = shared_library(
    'test_version', utils_sources, platform_sources, core_sources, feature_sources, startup_sources, proxy_sources,
    name_prefix : '',
    include_directories : minhook_inc,
    link_with : minhook,
    vs_module_defs : 'src/proxy/version.def',
    c_args : ['-DWSMOD_TARGET_EXE="probe.exe"'],
    link_args : loader_args,
    build_by_default : false
)

# the stand-in program the loader is injected into
probe = executable(
    'probe', 'tests/probe/probe.c',
    # its functions are public on purpose: the tests find them by address, not through a header
    c_args : ['-Wno-missing-prototypes'],
    link_args : ['-lversion', '-lshell32'],
    build_by_default : false
)

wine = find_program('wine', required : false)
if wine.found()
    test(
        'wine', find_program('tests/run_wine_test.sh'),
        args : [probe, test_version, example_mod, meson.current_build_dir() / 'wine_work'],
        depends : [probe, test_version, example_mod],
        suite : 'wine', is_parallel : false, timeout : 300
    )
endif