# mods/meson.build - the example mod
#
# SPDX-License-Identifier: MIT
# Part of WildStar-Mod-Loader. See the LICENSE file in the repository root.
example_mod = shared_library('example_trace', 'example_trace/example_trace.c',
  name_prefix : '',
  link_args : ['-static-libgcc'])

# the C++ example needs a C++ compiler (x86_64-w64-mingw32-g++); skipped without one
if have_cpp
  shared_library('example_cpp', 'example_cpp/example_cpp.cpp',
    name_prefix : '',
    link_args : ['-static-libgcc', '-static-libstdc++'])
endif
