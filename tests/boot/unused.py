#!/usr/bin/env python3
"""Writes into a scene's packs what of the engine it doesn't use, as SplashEdit does for a game.

usage: unused.py <dir with scene_<n>.splashpack>...

The engine then gives the memory of those features to the heap (src/core/reclaim.ld), so a fixture also
tests that nothing it does calls into them.
"""
import pathlib, re, struct, sys

UNUSED = 100  # offsets in SPLASHPACKFileHeader
# Feature bits by the count or table offset that needs them: (offset, format, first version that has it).
DATA = {5: [(84, 'H', 0), (104, 'H', 0)], 4: [(112, 'H', 0)], 10: [(114, 'H', 22)], 8: [(120, 'I', 21)],
        3: [(132, 'H', 22), (140, 'I', 23)], 12: [(156, 'I', 28)], 15: [(168, 'I', 32)], 27: [(180, 'I', 36)]}
# Feature bits (src/core/usedfeatures.hh) by the Lua table that needs them.
TABLES = {b'Net': 1, b'MemCard': 8, b'Agent': 10, b'Movie': 16, b'Music': 26, b'Sprite': 3, b'Tile': 3,
          b'SkinnedAnim': 4, b'Cutscene': 5, b'Animation': 5, b'Particles': 15}

for d in sys.argv[1:]:
    packs = {p: bytearray(p.read_bytes()) for p in pathlib.Path(d).glob('scene_*.splashpack')}
    used = 0
    for b in packs.values():
        for table, bit in TABLES.items():
            if re.search(rb'(?<![A-Za-z0-9_])' + table + rb'(?![A-Za-z0-9_])', b): used |= 1 << bit
        version = struct.unpack_from('<H', b, 2)[0]
        for bit, fields in DATA.items():
            for at, fmt, since in fields:
                if version >= since and struct.unpack_from('<' + fmt, b, at)[0]: used |= 1 << bit
    word = sum(1 << b for b in {*TABLES.values(), *DATA}) & ~used
    for p, b in packs.items():
        struct.pack_into('<I', b, UNUSED, word)
        p.write_bytes(b)
    print('unused features: %#x' % word)
