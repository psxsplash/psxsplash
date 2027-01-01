#!/usr/bin/env python3
"""Write the sample banks of fixture-banks/ and the preload list of its scene.

usage: tests/boot/mkbanks.py <fixture-banks dir>

Run after exporting scene/banks.scene into the directory. Each bank holds one
clip, `tone`: 1.5 s of square wave at 44100 Hz written straight as SPU ADPCM
(filter 0, so every nibble is a sample), 441 Hz in `pre` and 882 Hz in `swap`.
`pre` goes on the preload list after the scene .SPU's clips; `swap` is loaded
by the script. Bank files are named upper-case, as the engine asks for them.
File layouts: src/audio/soundbank.hh.
"""
import os
import struct
import sys

RATE = 44100
SECONDS = 1.5
SHIFT = 2  # a nibble n plays as (n << 12) >> 2


def square(half_period):
    """ADPCM blocks of a square wave, 28 samples each, end flag on the last."""
    samples = int(RATE * SECONDS)
    samples -= samples % 28
    nibbles = [7 if (i // half_period) % 2 == 0 else 8 for i in range(samples)]  # 8 is -8
    out = bytearray()
    for b in range(0, samples, 28):
        flags = 1 if b + 28 >= samples else 0
        out += bytes([SHIFT, flags])
        chunk = nibbles[b:b + 28]
        out += bytes(chunk[i] | (chunk[i + 1] << 4) for i in range(0, 28, 2))
    return bytes(out)


def name(s):
    return bytes([len(s)]) + s.encode()


def pad4(b):
    return b + bytes(-len(b) % 4)


def bank(clips):
    out = b"SB" + bytes([1, 0]) + struct.pack("<HH", len(clips), 0)
    out += b"".join(name(n) for n, _ in clips)
    out = pad4(out)
    for _, data in clips:
        out += pad4(struct.pack("<IHBB", len(data), RATE, 0, 0) + data)
    return out


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__.strip().splitlines()[2])
    d = sys.argv[1]
    for bank_name, half in (("pre", 50), ("swap", 25)):
        with open(os.path.join(d, bank_name.upper() + ".SPB"), "wb") as f:
            f.write(bank([("tone", square(half))]))
    spu = os.path.join(d, "scene_0.spu")
    with open(spu, "rb") as f:
        data = f.read()
    if data[:2] != b"SA" or struct.unpack_from("<H", data, 2)[0] != 0:
        sys.exit("mkbanks: expected the exported scene_0.spu of banks.scene, which has no clips")
    with open(spu, "wb") as f:
        f.write(data[:4] + b"BK" + bytes([1, 0]) + name("pre"))


if __name__ == "__main__":
    main()
