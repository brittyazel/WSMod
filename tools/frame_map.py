"""frame_map.py - name the shaders in a frame_probe capture, using the game's extracted .sho shader files.
Usage: python3 tools/frame_map.py wsmod.log [SHADER_DIR]
Prints the last capture in the log with "ps 45" turned into "ps 45 LightPS#3" (#3 is the variant: its
place in the .sho file). SHADER_DIR defaults to $WILDSTAR_SHADERS or the extracted Shaders folder.
A .sho file holds the compiled variants of one shader one after another, each a DXBC blob: "DXBC", a
16-byte checksum, then a 4-byte version and the 4-byte total size. frame_probe logs that checksum."""

# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

import os
import re
import sys

# where the game's shader files were extracted to, unless SHADER_DIR or $WILDSTAR_SHADERS says otherwise
DEFAULT_DIR = '/mnt/storage/WildStar/original_files/Extracted/Shaders'


def shader_names(folder):
    """Names every DXBC blob in every <name>.<stage>_4_0, _4_1, _5_0 or _5_1 .sho file in `folder` (a path).
    Returns a dict: checksum (32 hex digits) -> 'Name#variant'; the first blob with a checksum keeps it."""
    names = {}
    for file in sorted(os.listdir(folder)):
        m = re.match(r'(.+)\.(ps|vs|gs|hs|ds|cs)_[45]_[01]\.sho$', file)
        if not m:
            continue
        data = open(os.path.join(folder, file), 'rb').read()
        at, variant = data.find(b'DXBC'), 0
        while at >= 0 and at + 32 <= len(data):
            size = int.from_bytes(data[at + 24:at + 28], 'little')
            names.setdefault(data[at + 4:at + 20].hex(), f'{m[1]}#{variant}')
            variant += 1
            at = data.find(b'DXBC', at + max(size, 4))
    return names


def main():
    """Reads the log's shader checksums, textures and last capture, then prints the capture with its shaders named and
    a list of the textures it used. Takes its arguments from sys.argv (the log, and SHADER_DIR if given); returns
    nothing, and exits with the usage text or a message if the arguments are wrong or the log has no capture."""
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    folder = sys.argv[2] if len(sys.argv) == 3 else os.environ.get('WILDSTAR_SHADERS', DEFAULT_DIR)
    names = shader_names(folder)
    shader = {}  # ('ps', '45') -> name
    texture = {}  # '7' -> '3440x1440 R16G16B16A16_FLOAT rt srv'
    capture = []  # the lines of the last capture, from 'capture of ...' to 'capture done'
    for line in open(sys.argv[1], encoding='utf-8', errors='replace'):
        m = re.search(r'frame_probe: (.*)$', line.rstrip('\n'))
        if not m:
            continue
        text = m[1]
        if s := re.match(r'(ps|vs) (\d+) = checksum ([0-9a-f]{32})', text):
            shader[(s[1], s[2])] = names.get(s[3], '?')
        elif t := re.match(r'texture (\d+) = (\S+ \S+(?: (?:rt|ds|srv))*)', text):
            texture[t[1]] = t[2]
        elif text.startswith('capture of '):
            capture = [text]
        elif capture and capture[-1] != 'capture done':
            capture.append(text)
    if not capture:
        sys.exit('no capture in this log: create wsmod\\capture_frame while the game runs')

    def name_shaders(m):
        """Takes a match of 'vs 3' or 'ps 45' (stage, number) and returns its text with the shader's name added, or
        '?' when the log gave no checksum for it or the checksum is in no .sho file."""
        return f'{m[1]} {m[2]} {shader.get((m[1], m[2]), "?")}'

    used = set()  # the textures the capture's draws used, as targets or read
    for text in capture:
        if text.startswith('draw '):
            text = re.sub(r'\b(vs|ps) (\d+)', name_shaders, text)
            for part in re.findall(r'\| (?:rt|t) ([^|]*)', text):
                used.update(re.findall(r'\d+', part.split(' ds ')[0]))
            used.update(re.findall(r'ds (\d+)', text))
        print(text)
    print('\ntextures in this capture:')
    for tid in sorted(used, key=int):
        print(f'  {tid:>5}  {texture.get(tid, "(made before the feature was on)")}')


if __name__ == '__main__':
    main()
