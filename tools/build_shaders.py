"""build_shaders.py - compile a feature's HLSL into a C header of bytecode arrays, with Microsoft fxc under Wine.
Usage: FXC=/path/to/fxc.exe python3 tools/build_shaders.py [--check]
The loader carries compiled bytecode so the game never compiles a shader. Run this after changing a .hlsl file and
commit the header with it. With --check it compiles nothing: it says whether each header was made from its .hlsl file
and what that includes as they are now, but for comments (run by `meson test --suite host`). FXC is the path of Windows Kit 8.0's fxc.exe (the game's own compiler); Wine must use the
native d3dcompiler_46 next to it, not its own (WINEDLLOVERRIDES below)."""

# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

import concurrent.futures
import hashlib
import os
import re
import subprocess
import sys
import tempfile

# the shader compiler: Windows Kit 8.0's fxc.exe, as the game was built with
FXC = os.environ.get('FXC')
# the repository, which the paths in SHADERS start from
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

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
        ('give_ps', 'ps_5_0', 'cmaa2_give_ps'),
        ('give_soft_ps', 'ps_5_0', 'cmaa2_give_soft_ps'),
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
    """Takes an absolute Unix `path` and returns it as fxc under Wine takes it: fxc reads an argument starting with /
    as an option, and Wine maps Z: to the Unix root."""
    return 'Z:' + path.replace('/', '\\')


def compile_one(source, entry, profile, folder):
    """Compiles the shader `entry` (an entry point name) of `source` (the .hlsl's path) for `profile` (such as
    'ps_4_0'), stripped of reflection and debug data, into a file in `folder`, and returns its bytecode as bytes.
    Exits with fxc's output if it fails."""
    out = os.path.join(folder, entry + '.dxbc')
    env = dict(os.environ, WINEDLLOVERRIDES='d3dcompiler_46=n', WINEDEBUG='-all')
    result = subprocess.run(['wine', FXC, '/nologo', '/O3', '/Qstrip_reflect', '/Qstrip_debug', '/T', profile,
                             '/E', entry, '/Fo', windows_path(out), windows_path(source)], env=env, capture_output=True,
                            text=True)
    if result.returncode != 0 or not os.path.exists(out):
        sys.exit(f'{source} {entry}: fxc failed\n{result.stdout}{result.stderr}')
    return open(out, 'rb').read()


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
    With the argument --check only compares them. Returns nothing; exits with the usage text if FXC is not set, or if fxc
    fails."""
    if sys.argv[1:] == ['--check']:
        check()
        return
    if not FXC:
        sys.exit(__doc__)
    for source, header, entries in SHADERS:
        lines = [f'// {os.path.basename(header)} - compiled from {os.path.basename(source)} by tools/build_shaders.py. '
                 'Do not edit; run the script.', made_from(source, entries), '//', '// SPDX-License-Identifier: MIT',
                 '// Part of WSMod. See the LICENSE file in the repository root.', '',
                 f'#ifndef WSMOD_{os.path.basename(header)[:-2].upper()}_H',
                 f'#define WSMOD_{os.path.basename(header)[:-2].upper()}_H', '']
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(ROOT, source)
            with concurrent.futures.ThreadPoolExecutor(4) as pool:
                codes = list(pool.map(lambda shader: compile_one(path, shader[0], shader[1], folder), entries))
            for (entry, profile, name), code in zip(entries, codes):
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
