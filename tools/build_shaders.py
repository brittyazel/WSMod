"""build_shaders.py - compile the features' HLSL into C headers of bytecode arrays, with Microsoft's compiler.
Usage: python3 tools/build_shaders.py [--check]
The loader carries compiled bytecode so the game never compiles a shader. Run this after changing a .hlsl file and
commit the header with it. With --check it compiles nothing: it says whether each header was made from its .hlsl file
and what that includes as they are now, but for comments (run by `meson test --suite host`).
It needs Wine, MinGW-w64 (for compile_shaders.c, which calls the compiler) and a 64-bit d3dcompiler_47.dll of
Microsoft's: every Windows since 8.1 has one in System32. Put it into dependencies/, which git ignores, or give its path
in D3DCOMPILER. Wine's own DLL of that name will not do."""

# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

import hashlib
import os
import re
import subprocess
import sys
import tempfile

# the repository, which the paths in SHADERS start from
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# the shader compiler, and the program that calls it
D3DCOMPILER = os.path.abspath(os.environ.get('D3DCOMPILER') or os.path.join(ROOT, 'dependencies', 'd3dcompiler_47.dll'))
CALLER = os.path.join(ROOT, 'tools', 'compile_shaders.c')

# every feature's shaders: (source, header, [(entry point, profile, C array name)])
SHADERS = [
    ('src/graphics/distance_render/distance_render.hlsl', 'src/graphics/distance_render/distance_render_shaders.h', [
        ('land_vs', 'vs_4_0', 'distance_render_land_vs'),
        ('land_ps', 'ps_4_0', 'distance_render_land_ps'),
    ]),
    ('src/graphics/distance_render/sea.hlsl', 'src/graphics/distance_render/sea_shaders.h', [
        ('sea_distance_ps', 'ps_4_0', 'sea_distance_ps'),
        ('sea_land_ps', 'ps_4_0', 'sea_land_ps'),
        ('sea_hidden_ps', 'ps_4_0', 'sea_hidden_ps'),
        ('sea_surface_vs', 'vs_4_0', 'sea_surface_vs'),
    ]),
    ('src/graphics/lod/lod.hlsl', 'src/graphics/lod/lod_shaders.h', [
        ('stand_in_vs', 'vs_4_0', 'lod_stand_in_vs'),
        ('stand_in_ps', 'ps_4_0', 'lod_stand_in_ps'),
        ('stand_in_depth_ps', 'ps_4_0', 'lod_stand_in_depth_ps'),
        ('simple_vs', 'vs_4_0', 'lod_simple_vs'),
        ('simple_ps', 'ps_4_0', 'lod_simple_ps'),
        ('simple_depth_ps', 'ps_4_0', 'lod_simple_depth_ps'),
    ]),
    ('src/graphics/lod/model_pictures.hlsl', 'src/graphics/lod/model_pictures_shaders.h', [
        ('picture_vs', 'vs_4_0', 'lod_picture_vs'),
        ('picture_ps', 'ps_4_0', 'lod_picture_ps'),
    ]),
    ('src/graphics/lighting/lighting.hlsl', 'src/graphics/lighting/lighting_shaders.h', [
        ('world_ps', 'ps_4_0', 'lighting_world_ps'),
        ('world_graded_ps', 'ps_4_0', 'lighting_world_graded_ps'),
        ('bloom_ps', 'ps_4_0', 'lighting_bloom_ps'),
        ('sky_ps', 'ps_4_0', 'lighting_sky_ps'),
        ('sky_haze_ps', 'ps_4_0', 'lighting_sky_haze_ps'),
    ]),
    ('src/graphics/lighting/hdr.hlsl', 'src/graphics/lighting/hdr_shaders.h', [
        ('show_ps', 'ps_4_0', 'hdr_show_ps'),
    ]),
    ('src/graphics/ssao/assao.hlsl', 'src/graphics/ssao/assao_shaders.h', [
        ('split_ps', 'ps_5_0', 'assao_split_ps'),
        ('smaller_ps', 'ps_5_0', 'assao_smaller_ps'),
        ('look_ps', 'ps_5_0', 'assao_look_ps'),
        ('blur_ps', 'ps_5_0', 'assao_blur_ps'),
        ('apply_ps', 'ps_5_0', 'assao_apply_ps'),
    ]),
    ('src/graphics/ssao/ssao.hlsl', 'src/graphics/ssao/ssao_shaders.h', [
        ('apply_ps', 'ps_5_0', 'ssao_apply_ps'),
        ('direct_ps', 'ps_5_0', 'ssao_direct_ps'),
    ]),
    ('src/graphics/shadows/shadow_lighting.hlsl', 'src/graphics/shadows/shadow_lighting_shaders.h', [
        ('unshadowed_cs', 'cs_5_0', 'shadows_unshadowed_cs'),
    ]),
    ('src/graphics/shadows/shadow_filter.hlsl', 'src/graphics/shadows/shadow_filter_shaders.h', [
        ('filter_ps', 'ps_5_0', 'shadows_filter_ps'),
        ('compose_ps', 'ps_5_0', 'shadows_compose_ps'),
        ('blocks_ps', 'ps_5_0', 'shadows_blocks_ps'),
        ('settle_ps', 'ps_5_0', 'shadows_settle_ps'),
    ]),
    ('src/graphics/godrays/godrays.hlsl', 'src/graphics/godrays/godrays_shaders.h', [
        ('march_ps', 'ps_5_0', 'godrays_march_ps'),
        ('blur_ps', 'ps_5_0', 'godrays_blur_ps'),
        ('along_ps', 'ps_5_0', 'godrays_along_ps'),
        ('shrink_ps', 'ps_5_0', 'godrays_shrink_ps'),
        ('across_ps', 'ps_5_0', 'godrays_across_ps'),
        ('down_ps', 'ps_5_0', 'godrays_down_ps'),
        ('color_ps', 'ps_5_0', 'godrays_color_ps'),
        ('add_ps', 'ps_5_0', 'godrays_add_ps'),
    ]),
    ('src/graphics/cmaa2/cmaa2.hlsl', 'src/graphics/cmaa2/cmaa2_shaders.h', [
        ('take_ps', 'ps_5_0', 'cmaa2_take_ps'),
        ('take_wide_ps', 'ps_5_0', 'cmaa2_take_wide_ps'),
        ('give_ps', 'ps_5_0', 'cmaa2_give_ps'),
        ('give_wide_ps', 'ps_5_0', 'cmaa2_give_wide_ps'),
        ('give_soft_ps', 'ps_5_0', 'cmaa2_give_soft_ps'),
        ('give_soft_wide_ps', 'ps_5_0', 'cmaa2_give_soft_wide_ps'),
        ('EdgesColor2x2CS', 'cs_5_0', 'cmaa2_edges_cs'),
        ('ComputeDispatchArgsCS', 'cs_5_0', 'cmaa2_arguments_cs'),
        ('ProcessCandidatesCS', 'cs_5_0', 'cmaa2_candidates_cs'),
        ('DeferredColorApply2x2CS', 'cs_5_0', 'cmaa2_apply_cs'),
    ]),
    ('src/graphics/cmaa2/last_frame.hlsl', 'src/graphics/cmaa2/last_frame_shaders.h', [
        ('last_frame_ps', 'ps_5_0', 'cmaa2_last_frame_ps'),
    ]),
    ('src/performance/occlusion_cull/occlusion_cull.hlsl', 'src/performance/occlusion_cull/occlusion_cull_shaders.h', [
        ('reduce_cs', 'cs_5_0', 'occlusion_cull_reduce_cs'),
    ]),
    ('src/platform/d3d11/fullscreen.hlsl', 'src/platform/d3d11/fullscreen_shaders.h', [
        ('fullscreen_vs', 'vs_4_0', 'fullscreen_vs'),
    ]),
]


def windows_path(path):
    """Takes an absolute Unix `path` and returns it as a program under Wine takes it: Wine maps Z: to the Unix root."""
    return 'Z:' + path.replace('/', '\\')


def compile_all(folder):
    """Compiles every shader of SHADERS with files in `folder`, and returns their bytecode as a dict from the C array's
    name to bytes. Exits with what the compiler said if one fails, or if a tool or the DLL is missing."""
    if not os.path.exists(D3DCOMPILER):
        sys.exit(f'{D3DCOMPILER} is not there\n\n{__doc__}')
    caller = os.path.join(folder, 'compile_shaders.exe')
    subprocess.run(['x86_64-w64-mingw32-gcc', '-std=c23', '-Wall', '-Wextra', '-Werror', '-O1', '-municode',
                    '-o', caller, CALLER], check=True)
    outputs = {}
    shaders = os.path.join(folder, 'shaders.txt')
    with open(shaders, 'w', encoding='utf-8') as lines:
        for source, _, entries in SHADERS:
            for entry, profile, name in entries:
                outputs[name] = os.path.join(folder, name + '.dxbc')
                line = [windows_path(os.path.join(ROOT, source)), entry, profile, windows_path(outputs[name])]
                lines.write('|'.join(line) + '\n')
    env = dict(os.environ, WINEDLLOVERRIDES='d3dcompiler_47=n', WINEDEBUG='-all')
    result = subprocess.run(['wine', caller, windows_path(D3DCOMPILER), windows_path(shaders)], env=env,
                            capture_output=True, text=True, errors='replace')
    if result.returncode != 0:
        sys.exit(f'the shaders were not compiled, no header is changed\n{result.stdout}{result.stderr}')
    codes = {}
    for name, output in outputs.items():
        with open(output, 'rb') as file:
            codes[name] = file.read()
    return codes


def whole_text(path):
    """Takes the `path` of a .hlsl file or a header and returns its text as the compiler sees it: without comments and
    with what it includes put in, each run of blanks as one. An include that is not there stays a line: a library may
    have one in a part that is switched off (the compiler stops at any other)."""
    text = open(path, encoding='utf-8', errors='replace').read()
    text = re.sub(r'/\*.*?\*/|//[^\n]*', '', text, flags=re.S)
    lines = []
    for line in text.split('\n'):
        found = re.match(r'\s*#\s*include\s*"([^"]+)"', line)
        included = os.path.join(os.path.dirname(path), found[1]) if found else ''
        lines.append(whole_text(included) if os.path.exists(included) else ' '.join(line.split()))
    return '\n'.join(line for line in lines if line)


def made_from(source, entries):
    """Takes a `source` of SHADERS and its `entries`, and returns the line that says in a header what it was made
    from."""
    text = whole_text(os.path.join(ROOT, source)) + repr(entries)
    return f'// Made from: {hashlib.sha256(text.encode()).hexdigest()}'


def check():
    """Exits with the names of the headers that were not made from their sources as they are now, if there are any."""
    old = [header for source, header, entries in SHADERS
           if made_from(source, entries) not in open(os.path.join(ROOT, header), encoding='utf-8').read().split('\n')]
    if old:
        sys.exit('older than their .hlsl files or what those include, run tools/build_shaders.py:\n' + '\n'.join(old))
    print(f'{len(SHADERS)} shader headers are up to date')


def main():
    """Writes each header in SHADERS: a C array of bytecode for each of its shaders, laid out as the IDE formats it.
    With the argument --check only compares them. Returns nothing; exits before any header is written if a shader cannot
    be compiled."""
    if sys.argv[1:] == ['--check']:
        check()
        return
    with tempfile.TemporaryDirectory() as folder:
        codes = compile_all(folder)
    for source, header, entries in SHADERS:
        lines = [f'// {os.path.basename(header)} - compiled from {os.path.basename(source)} by tools/build_shaders.py. '
                 'Do not edit; run the script.', made_from(source, entries), '//', '// SPDX-License-Identifier: MIT',
                 '// Part of WSMod. See the LICENSE file in the repository root.', '',
                 f'#ifndef WSMOD_{os.path.basename(header)[:-2].upper()}_H',
                 f'#define WSMOD_{os.path.basename(header)[:-2].upper()}_H', '']
        for entry, profile, name in entries:
            code = codes[name]
            lines.append(f'// {entry}, {profile}, {len(code)} bytes')
            lines.append(f'static const unsigned char {name}[] = {{')
            for at in range(0, len(code), 16):
                # laid out as the IDE formats it (8-space continuation, closing brace at 4)
                lines.append(' ' * 8 + ', '.join(f'0x{b:02x}' for b in code[at:at + 16]) + ',')
            lines.append('    };')
            lines.append('')
        lines.append('#endif')
        open(os.path.join(ROOT, header), 'w').write('\n'.join(lines) + '\n')
        print(f'{header}: {len(entries)} shaders')


if __name__ == '__main__':
    main()
