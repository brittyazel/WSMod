# meson.build - build definition for WildStar-Mod-Loader
#
# Cross-compiles the loader (a VERSION.dll proxy) for 64-bit Windows with MinGW-w64, and builds
# the host-side unit tests natively. See the README for the commands.
#
# SPDX-License-Identifier: MIT
# Part of WildStar-Mod-Loader. See the LICENSE file in the repository root.

project('wildstar-mod-loader', 'c',
  version : '0.1.0',
  license : 'MIT',
  default_options : ['c_std=c11', 'cpp_std=c++17', 'warning_level=2', 'werror=true',
                     'buildtype=plain', 'optimization=2', 'debug=false'])

# The unit tests run on the build machine, so a cross build also needs a native compiler.
if meson.is_cross_build()
  add_languages('c', native : true)
endif

# C++ is only needed for the C++ example mod; the build works without a C++ compiler
have_cpp = add_languages('cpp', required : false, native : false)

# --------------------------------------------------------------
# ------------------------- Sources ----------------------------
# the version string the loader writes to wsmod.log at startup
add_project_arguments('-DWSMOD_VERSION="@0@"'.format(meson.project_version()), language : 'c')

# --------------------------------------------------------------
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
minhook = static_library('minhook',
    files('third_party/minhook/src/buffer.c',
    'third_party/minhook/src/hook.c',
    'third_party/minhook/src/trampoline.c',
    'third_party/minhook/src/hde/hde64.c'
    ),
  include_directories : include_directories('third_party/minhook/include'),
  override_options : ['warning_level=0', 'werror=false'])
minhook_inc = include_directories('third_party/minhook/include')


# --------------------------------------------------------------
# -------------------------- Loader ----------------------------
# --------------------------------------------------------------
# This is the DLL that is dropped next to WildStar64.exe as VERSION.dll
loader_args = ['-static-libgcc', '-Wl,--kill-at']
shared_library('version', core_sources, proxy_sources,
  name_prefix : '',
  include_directories : minhook_inc,
  link_with : minhook,
  vs_module_defs : 'src/proxy/version.def',
  link_args : loader_args)

subdir('mods')
subdir('tests')
