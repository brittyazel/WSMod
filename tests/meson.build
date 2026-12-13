# tests/meson.build - unit tests (native) and the Wine integration test
#
#   meson test -C build --suite host    unit tests of the pure modules, with ASan/UBSan
#   meson test -C build --suite wine    proxy + entry hook + patch + hook under Wine
#
# SPDX-License-Identifier: MIT
# Part of WildStar-Mod-Loader. See the LICENSE file in the repository root.

# host unit tests: built for the build machine, with sanitizers
sanitize = ['-fsanitize=address,undefined']
test_core = executable('test_core', files('test_core.c'), pure_sources,
  native : true,
  c_args : sanitize,
  link_args : sanitize)
test('unit', test_core, suite : 'host')

# the proxy variant that targets probe.exe instead of the game
test_version = shared_library('version', core_sources, proxy_sources,
  name_prefix : '',
  include_directories : minhook_inc,
  link_with : minhook,
  vs_module_defs : join_paths(meson.project_source_root(), 'src/proxy/version.def'),
  c_args : ['-DWSMOD_TARGET_EXE="probe.exe"'],
  link_args : loader_args,
  build_by_default : false)

# the stand-in program the loader is injected into
probe = executable('probe', 'probe/probe.c',
  link_args : ['-lversion', '-lshell32'],
  build_by_default : false)

wine = find_program('wine', required : false)
if wine.found()
  test('wine', find_program('run_wine_test.sh'),
    args : [probe, test_version, example_mod, meson.current_build_dir() / 'wine_work'],
    depends : [probe, test_version, example_mod],
    suite : 'wine', is_parallel : false, timeout : 300)
endif
