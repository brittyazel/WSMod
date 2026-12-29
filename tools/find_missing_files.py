"""find_missing_files.py - find the files the game's data and code name that are not in its archives
Usage: python3 tools/find_missing_files.py GAME_DIR [--all]
       python3 tools/find_missing_files.py GAME_DIR --check
GAME_DIR is the folder with Patch and Client64 in it; it is only read. Every table, model, prop, dungeon, sky, map and
interface file is searched for names of files, and so is the program (a few minutes, on several processes). Each name
that is not in the archives is printed with the file that may have been meant:
  moved    the only file with the same name in another folder (or, with "one of", several)
  spelled    one file in the same folder whose name differs by up to 3 letters, but not in a number
A picture that is there only cut into parts ("x.armor_boots.tex" for "x.tex") is not missing: the game puts the part's
name in itself.
With --all, those without a candidate are printed too: most never shipped. The nearest name is not always the right one
(a moon was nearest to a sun), so look at each before adding it to src/fixes/asset_names/names.c.
--check instead compares that list with the archives: no wrong name may be there, and every right one must be."""

# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

import collections
import lzma
import mmap
import multiprocessing
import os
import re
import struct
import sys
import zlib

ARCHIVES = ('ClientData', 'ClientDataEN')
# the kinds of file that name others
SEARCHED = {'xml', 'lua', 'tbl', 'sky', 'form', 'map', 'm3', 'i3', 'dgn', 'area'}
KINDS = 'tex|m3|sky|area|i3|dgn|bk2|xml|lua|tbl|form|map|ttf|tga|psd|dds|png|jpg|bmp'
# the game looks for a picture that is not there as .tex
PICTURES = {'tga', 'psd', 'dds', 'png', 'bmp'}
NARROW = re.compile(rb'[\x20-\x7e]{5,}')
WIDE = re.compile(rb'(?:[\x20-\x7e]\0){5,}')
FILE_NAME = re.compile(r'''[^"'<>|*?=;,(){}\[\]]*\.(?:''' + KINDS + r')(?![A-Za-z0-9_])', re.I)
LIST = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'src/fixes/asset_names/names.c')
PROGRAM = 'Client64/WildStar64.exe'


def mapped(path):
    """Maps the file at `path` for reading and returns the map."""
    with open(path, 'rb') as file:
        return mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ)


def blocks_of(data):
    """Reads the table of blocks of an .index or .archive (`data`, mapped). Returns the (offset, size) of each block,
    and the four fields of the root one: magic, version and two numbers."""
    header = struct.unpack_from('<4sI512xQQQIII', data, 0)
    offset, count, root = header[4], header[5], header[7]
    blocks = [struct.unpack_from('<QQ', data, offset + 16 * i) for i in range(count)]
    return blocks, struct.unpack_from('<4sIII', data, blocks[root][0])


class Archive:
    """One of the game's archives: `files` has, for each path, how it is packed, its two sizes, and its SHA-1."""

    def __init__(self, folder, name):
        """Reads the index `name` in `folder` (the game's Patch folder)."""
        self.path = os.path.join(folder, name)
        self.files = {}
        self.data = None
        index = mapped(self.path + '.index')
        blocks, (magic, _, _, root) = blocks_of(index)
        if magic != b'XDIA':
            sys.exit(f'{self.path}.index: not an index this knows')
        self.walk(index, blocks, root, '')

    def walk(self, index, blocks, block, path):
        """Adds the files of the folder in `block` of the `index`, whose path is `path`, and of those in it."""
        offset = blocks[block][0]
        folders, files = struct.unpack_from('<II', index, offset)
        names = offset + 8 + 8 * folders + 56 * files

        def name_at(at):
            """Returns the name that starts `at` bytes into the folder's names."""
            return index[names + at:index.find(b'\0', names + at)].decode('latin1')

        for i in range(files):
            entry = struct.unpack_from('<II8sQQ20s4x', index, offset + 8 + 8 * folders + 56 * i)
            self.files[path + name_at(entry[0])] = (entry[1], entry[3], entry[4], entry[5])
        for i in range(folders):
            name, child = struct.unpack_from('<II', index, offset + 8 + 8 * i)
            self.walk(index, blocks, child, path + name_at(name) + '\\')

    def read(self, path):
        """Returns the unpacked bytes of the file at `path`, or None if the archive does not hold them."""
        if self.data is None:
            self.data = mapped(self.path + '.archive')
            self.blocks, (_, _, count, table) = blocks_of(self.data)
            entries = (struct.unpack_from('<I20sQ', self.data, self.blocks[table][0] + 32 * i) for i in range(count))
            self.block_of = {sha1: block for block, sha1, _ in entries}
        packing, size, _, sha1 = self.files[path]
        if sha1 not in self.block_of:
            return None
        offset, packed_size = self.blocks[self.block_of[sha1]]
        packed = self.data[offset:offset + packed_size]
        if packing == 1:
            return packed[:size]
        if packing == 3:
            return zlib.decompress(packed)
        return lzma.LZMADecompressor().decompress(packed[:5] + struct.pack('<Q', size) + packed[5:])


def names_in(data, wide_only=False):
    """Returns the set of file names with a folder in `data` (bytes), as text of 8 or 16 bits a character, or only of
    16."""
    runs = [] if wide_only else [run.group().decode('latin1') for run in NARROW.finditer(data) if b'.' in run.group()]
    runs += [run.group()[::2].decode('latin1') for run in WIDE.finditer(data)]
    found = (match.group().strip() for run in runs for match in FILE_NAME.finditer(run))
    return {name for name in found if '\\' in name or '/' in name}


def start_worker(folder):
    """Opens the archives in `folder` for a worker process, which gives way to everything else."""
    global g_archives
    os.nice(19)
    g_archives = {name: Archive(folder, name) for name in ARCHIVES}


def search(job):
    """Searches one file: `job` is its archive's name and its path. Returns the path and the names in it."""
    archive, path = job
    data = g_archives[archive].read(path)
    # the land of a map is 14 GB, and has its names in 16 bits
    return path, names_in(data, path.lower().endswith('.area')) if data else set()


def folded(name):
    """Returns `name` as names are compared, a picture's as .tex."""
    name = re.sub(r'\\+', r'\\', name.replace('/', '\\')).lower()
    stem, _, kind = name.rpartition('.')
    return stem + '.tex' if kind in PICTURES else name


def cut_pictures(paths):
    """Returns the names (folded) of the pictures that are in `paths` only as parts: x.tex for x.<part>.tex."""
    parts = (re.fullmatch(r'(.*\\[^\\.]+)\.[^\\.]+\.tex', path) for path in paths)
    return {part[1] + '.tex' for part in parts if part}


def distance(a, b, most):
    """Returns how many letters to change, add, or drop to make `a` into `b`, or `most` + 1 if more than `most`."""
    if abs(len(a) - len(b)) > most:
        return most + 1
    row = list(range(len(b) + 1))
    for i, letter in enumerate(a, 1):
        above, row = row, [i]
        for j, other in enumerate(b, 1):
            row.append(min(above[j] + 1, row[-1] + 1, above[j - 1] + (letter != other)))
        if min(row) > most:
            return most + 1
    return row[-1]


def candidate(name, by_name, folders):
    """Finds what may have been meant by the missing `name` (folded). `by_name`: the paths of each file name;
    `folders`: the file names in each folder. Returns 'moved' or 'spelled' and the paths, or None."""
    folder, _, file = name.rpartition('\\')
    if file in by_name:
        return 'moved', by_name[file]
    kind = file.rpartition('.')[2]
    numbers = [int(n) for n in re.findall(r'\d+', file)]
    near = sorted((distance(file, other, 3), other) for other in folders.get(folder, ())
                  if other.rpartition('.')[2] == kind and [int(n) for n in re.findall(r'\d+', other)] == numbers)
    if near and near[0][0] <= 3 and (len(near) == 1 or near[1][0] > near[0][0]):
        return 'spelled', [folder + '\\' + near[0][1]]
    return None


def listed():
    """Returns the pairs (wrong, right) in names.c."""
    text = open(LIST, encoding='ascii').read()
    entries = re.findall(r'\{\s*((?:"[^"]*"\s*)+),\s*((?:"[^"]*"\s*)+),\s*\}', text)
    return [tuple(''.join(re.findall(r'"([^"]*)"', part)).replace('\\\\', '\\') for part in entry) for entry in entries]


def check(paths):
    """Compares names.c with `paths` (the archives', folded). Prints what is wrong; returns whether nothing is."""
    pairs = listed()
    parts = cut_pictures(paths)
    wrong = [f'{a}: is there' for a, _ in pairs if folded(a) in paths]
    wrong += [f'{a}: is there, in parts' for a, _ in pairs if folded(a) in parts]
    wrong += [f'{b}: is not there' for _, b in pairs if folded(b) not in paths]
    print('\n'.join(wrong + [f'{len(pairs)} names, {len(wrong)} wrong']))
    return bool(pairs) and not wrong


def main():
    """Runs the search or the check the command line asks for."""
    options = [a for a in sys.argv[1:] if a.startswith('--')]
    places = [a for a in sys.argv[1:] if not a.startswith('--')]
    if len(places) != 1 or not set(options) <= {'--all', '--check'}:
        sys.exit(__doc__)
    folder = os.path.join(places[0], 'Patch')
    archives = {name: Archive(folder, name) for name in ARCHIVES}
    paths = {folded(path): path for archive in archives.values() for path in archive.files}
    if '--check' in options:
        sys.exit(0 if check(paths) else 1)

    jobs = [(name, path) for name, archive in archives.items() for path in archive.files
            if path.rpartition('.')[2].lower() in SEARCHED]
    users = collections.defaultdict(set)
    shown = {}
    program = os.path.join(places[0], PROGRAM)
    results = [(PROGRAM, names_in(open(program, 'rb').read()))] if os.path.exists(program) else []
    with multiprocessing.Pool(max(1, (os.cpu_count() or 2) // 2), start_worker, (folder,)) as pool:
        results += pool.imap_unordered(search, jobs, 16)
    for path, names in results:
        for name in names:
            users[folded(name)].add(path)
            shown.setdefault(folded(name), name)

    by_name = collections.defaultdict(list)
    folders = collections.defaultdict(set)
    for path in paths:
        place, _, file = path.rpartition('\\')
        by_name[file].append(path)
        folders[place].add(file)
    known = {folded(wrong) for wrong, _ in listed()}
    parts = cut_pictures(paths)
    missing = sorted(name for name in users if name not in paths and name not in parts)
    print(f'{len(jobs)} files searched: {len(users)} names, {len(missing)} not in the archives')
    for name in missing:
        found = candidate(name, by_name, folders)
        if not found and '--all' not in options:
            continue
        how, places_found = found or ('nothing', [])
        meant = (' one of' if len(places_found) > 1 else '') + ''.join(f'\n    {paths[p]}' for p in places_found[:4])
        used = ', '.join(sorted(users[name])[:2])
        print(f'{"(listed) " if name in known else ""}{how}: {shown[name]}{meant}\n    named in {used}')


if __name__ == '__main__':
    main()
