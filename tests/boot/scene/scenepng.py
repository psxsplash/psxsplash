"""The start of the generators in this folder: a PNG by a rule, and the scene they fill."""
import json
import os
import struct
import zlib


def png(path, w, h, texel):
    """texel(x, y) gives red, green, blue and alpha."""
    rows = b"".join(b"\0" + b"".join(bytes(texel(x, y)) for x in range(w)) for y in range(h))
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def empty_scene():
    """textalign.scene without its fonts: one object, no canvas."""
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "textalign.scene")) as f:
        scene = json.load(f)
    scene["fonts"] = []
    scene["canvases"] = []
    scene["objects"][0]["components"] = []
    return scene
