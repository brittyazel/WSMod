"""packet_decode.py - decode packets captured by packet_log, using Bezgelor's messages.json (struct-aware).
Usage: python3 tools/packet_decode.py wsmod.log [0x0111 ...]
The layouts come from Bezgelor's docs/community/protocol/messages.json; set BEZGELOR_MESSAGES_JSON to its path."""

# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

import collections
import json
import os
import re
import struct
import sys

# Bezgelor's protocol description: every message by number, and the structs the messages are made of
J = json.load(
    open(os.environ.get('BEZGELOR_MESSAGES_JSON', '/mnt/storage/bezgelor/docs/community/protocol/messages.json')))
# message number -> its description, for the messages whose layout is known (they have 'directions')
BY = {m['id']: m for m in J['messages'] if 'directions' in m}
# direction ('s2c' or 'c2s') -> struct name -> its description
STR = J['structs']


class EOF(Exception):
    """Raised when a layout reads past the end of the captured bytes."""
    pass


class R:
    """Reads a packet bit by bit, as the game writes it: each value's bits lowest first, each byte's bits lowest
    first. `p` is the position in bits."""

    def __init__(s, b):
        """Starts reading at the first bit of `b`, the packet's bytes."""
        s.b = b
        s.p = 0

    def bits(s, n):
        """Reads the next `n` bits and returns them as an unsigned number. Raises EOF if fewer than `n` are left."""
        if s.p + n > len(s.b) * 8: raise EOF
        o = s.p
        v = 0
        for i in range(n): v |= ((s.b[(o + i) >> 3] >> ((o + i) & 7)) & 1) << i
        s.p += n
        return v

    def align(s):
        """Skips to the start of the next byte (nothing if already there). Takes no arguments, returns nothing."""
        s.p = (s.p + 7) // 8 * 8


def count_of(spec, scopes):
    """Returns a count from the layout's `spec`: a constant ({'const': n}), or a field read earlier ({'field': name},
    times 'times'), looked for from the innermost of `scopes` (the dicts of the fields read so far) outward. Raises
    KeyError if no scope has the field."""
    if 'const' in spec: return spec['const']
    for sc in reversed(scopes):
        if spec['field'] in sc: return sc[spec['field']] * spec.get('times', 1)
    raise KeyError(spec['field'])


def fields(fs, r, scopes, out, d):
    """Reads the fields `fs` (a layout's list) from `r` (an R) into the dict `out`, each under its name (or '_').
    `scopes` are the dicts of the structs this one is inside, for counts that name their fields; `d` ('s2c' or 'c2s')
    is the direction, which picks the structs. Returns nothing; raises EOF, KeyError or NotImplementedError where the
    bytes or the layout run out."""
    for f in fs:
        t = f['type']
        n = f.get('name')
        if t == 'align_to_byte': r.align(); continue
        if t == 'uint':
            v = r.bits(f['bits'])
        elif t == 'bool':
            v = bool(r.bits(1))
        elif t == 'float32':
            v = round(struct.unpack('<f', r.bits(32).to_bytes(4, 'little'))[0], 4)
        elif t in ('wstring', 'string'):
            # a bit that says whether the length takes 15 bits or 7, the length, then 16- or 8-bit characters
            fl = r.bits(1)
            k = r.bits(15 if fl else 7)
            u = 16 if t == 'wstring' else 8
            v = ''.join(chr(r.bits(u)) for _ in range(k))
        elif t == 'wstring_z':
            # a 16-bit length, then 16-bit characters that end with a 0
            k = r.bits(16)
            v = ''.join(chr(r.bits(16)) for _ in range(k)).rstrip('\0')
        elif t == 'bytes':
            if f.get('aligned'): r.align()
            k = count_of(f['count'], scopes + [out])
            v = bytes(r.bits(8) for _ in range(k)).hex()
        elif t == 'struct':
            v = {}
            fields(STR[d][f['struct']]['fields'], r, scopes + [out], v, d)
        elif t == 'array':
            k = count_of(f['count'], scopes + [out])
            v = []
            if k > 100000: raise EOF  # a count that large means the layout is wrong here
            for _ in range(k):
                e = {}
                fields(f['element'], r, scopes + [out], e, d)
                v.append(e if len(e) != 1 else next(iter(e.values())))  # an element of one field is just its value
        elif t == 'union':
            # which layout follows depends on a field read earlier
            sel = count_of(f['discriminant'], scopes + [out])
            case = f['cases'].get(str(sel))
            v = {'case': sel}
            if case is None:
                v['unknown'] = True
            elif 'struct' in case:
                fields(STR[d][case['struct']]['fields'], r, scopes + [out], v, d)
            elif 'fields' in case:
                fields(case['fields'], r, scopes + [out], v, d)
        else:
            raise NotImplementedError(t)
        out[n or '_'] = v


def decode(mid, direction, payload):
    """Decodes message `mid` sent `direction` ('in': from the server, 'out': to it) from its payload bytes. Returns
    (name, fields, error or None, bits left over), or None if messages.json has no layout for it that way."""
    m = BY.get(mid)
    if not m: return None
    d = 's2c' if direction == 'in' else 'c2s'
    if d not in m['directions']: return None
    out = {}
    r = R(payload)
    err = None
    try:
        fields(m['directions'][d]['fields'], r, [], out, d)
    except EOF:
        err = 'ran out of bytes'
    except (KeyError, NotImplementedError) as e:
        err = '%s %s' % (type(e).__name__, e)
    return m['name'], out, err, len(payload) * 8 - r.p


def hexbytes(text):
    """Takes `text`, two-digit hex numbers apart by spaces, and returns them as bytes; other words are skipped."""
    return bytes(int(x, 16) for x in text.split() if len(x) == 2)


def load(path):
    """Reads the packet_log lines of the log at `path` and returns the captured packets as a dict: (direction 'in' or
    'out', message number) -> a list of (size, bytes, cut). Long packets span several log lines, the later ones
    starting 'more +0x...': those are joined to the packet before them on the same connection."""
    seen = collections.defaultdict(list)
    last = {}  # (direction, connection) -> the entry of the last packet seen on it, for its 'more' lines
    for l in open(path, errors='replace'):
        m = re.search(
            r'packet_log: (in |out) cipher (\S+) (?:number|inner) 0x([0-9a-f]{4})(?: of 0x[0-9a-f]+)? payload (\d+) bytes: ?([0-9a-f ]*)(\.\.\.)?',
            l)
        if m:
            lst = seen[(m[1].strip(), int(m[3], 16))]
            lst.append([int(m[4]), hexbytes(m[5]), bool(m[6])])
            last[(m[1], m[2])] = lst[-1]
            continue
        m = re.search(r'packet_log: (in |out) cipher (\S+) more \+0x[0-9a-f]+: ?([0-9a-f ]*)(\.\.\.)?', l)
        if m and (m[1], m[2]) in last:
            e = last[(m[1], m[2])]
            e[1] += hexbytes(m[3])
            e[2] = bool(m[4])
    return {k: [tuple(e) for e in v] for k, v in seen.items()}


def short(v, depth=0):
    """Returns the decoded value `v` as one line: lists show their first three elements, numbers above 255 are in hex,
    and strings are cut at 40 characters. `depth` is how deep in `v`'s parents this is (not used to limit it)."""
    if isinstance(v, dict): return '{' + ', '.join('%s=%s' % (k, short(x, depth + 1)) for k, x in v.items()) + '}'
    if isinstance(v, list): return '[%d: ' % len(v) + ', '.join(short(x, depth + 1) for x in v[:3]) + (
        ' ...' if len(v) > 3 else '') + ']'
    if isinstance(v, int) and v > 255: return hex(v)
    if isinstance(v, str) and len(v) > 40: return repr(v[:40]) + '...'
    return repr(v) if isinstance(v, str) else str(v)


# For each message number in the log (or only those given), in order: how many were captured, and the first one
# decoded
if __name__ == '__main__':
    seen = load(sys.argv[1])
    want = [int(x, 16) for x in sys.argv[2:]]
    for (d, i), v in sorted(seen.items(), key=lambda x: x[0][1]):
        if want and i not in want: continue
        size, b, cut = v[0]
        print(d, hex(i), len(v), 'samples; first', size, 'bytes' + (' (CUT: only %d captured)' % len(b) if cut else ''))
        r = decode(i, d, b)
        if r: print('   ', r[0], short(r[1])[:600], '| err:', r[2], '| leftover bits', r[3])
