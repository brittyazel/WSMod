# meson.build - build definition for WSMod
#
# Cross-compiles the loader (a VERSION.dll proxy) for 64-bit Windows with MinGW-w64, and builds
# the host-side unit tests natively. See the README for the commands.
#
# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

project(
    'wsmod', 'c',
    version : '0.1.0',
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

core_sources = files(
    'src/core/cmdline.c',
    'src/core/commandline_hook.c',
    'src/core/files.c',
    'src/core/hexbytes.c',
    'src/core/hook.c',
    'src/core/image.c',
    'src/core/loader.c',
    'src/core/log.c',
    'src/core/manifest.c',
    'src/core/memory.c',
    'src/core/mod_loader.c',
    'src/core/patch.c',
    'src/core/server_config.c',
    'src/core/server_settings.c',
    'src/core/textutil.c'
)

proxy_sources = files(
    'src/proxy/dllmain.c',
    'src/proxy/version_proxy.c'
)

# the modules with no Windows dependency: unit-tested natively
pure_sources = files(
    'src/core/cmdline.c',
    'src/core/hexbytes.c',
    'src/core/manifest.c',
    'src/core/server_config.c',
    'src/core/textutil.c'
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
    override_options : ['warning_level=0', 'werror=false']
)

# --------------------------------------------------------------
# -------------------------- Loader ----------------------------
# --------------------------------------------------------------
# This is the DLL that is dropped next to WildStar64.exe as VERSION.dll
loader_args = ['-static-libgcc', '-Wl,--kill-at']
shared_library(
    'version', core_sources, proxy_sources,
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
#   meson test -C buildDir --suite host    unit tests of the pure modules, with ASan/UBSan
#   meson test -C buildDir --suite wine    proxy + entry hook + patch + hook under Wine

# host unit tests: built for the build machine, with sanitizers
sanitize = ['-fsanitize=address,undefined']
test_core = executable(
    'test_core', files('tests/test_core.c'), pure_sources,
    native : true,
    c_args : sanitize,
    link_args : sanitize
)
test('unit', test_core, suite : 'host')

# the proxy variant that targets probe.exe instead of the game
# renamed from 'version' to avoid colliding with the main loader target
test_version = shared_library(
    'test_version', core_sources, proxy_sources,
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