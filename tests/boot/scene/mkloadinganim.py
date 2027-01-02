#!/usr/bin/env python3
"""Writes the scene of the loading screen animation check and builds fixture-loadinganim/.

usage: tests/boot/scene/mkloadinganim.py <splashpack-cli> <out dir>

The sheet has five cells of one colour each. Two images play four of them over a grey box, one
as large as its cell and one larger. A long sound makes the scene take a while to read.
"""
import json
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile
import wave
import zlib

COLOURS = [(248, 0, 0), (0, 248, 0), (0, 0, 248), (248, 248, 0), (248, 0, 248)]


def png(path, w, h, texel):
    rows = b"".join(b"\0" + b"".join(bytes(texel(x, y)) for x in range(w)) for y in range(h))
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def element(kind, name, rect, **more):
    return {"type": kind, "name": name, "visible": True, "rect": rect, "anchorMin": [0, 0], "anchorMax": [0, 0],
            "color": [0.5, 0.5, 0.5], **more}


def main():
    cli, out = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    here = os.path.dirname(os.path.abspath(__file__))
    scene = json.load(open(os.path.join(here, "textalign.scene")))
    with tempfile.TemporaryDirectory() as project:
        for d in ("scripts", "textures", "sounds"):
            os.mkdir(os.path.join(project, d))
        # A round cell: what is around it is see-through.
        png(os.path.join(project, "textures", "lamps.png"), 80, 16,
            lambda x, y: (*COLOURS[x // 16], 255 if (x % 16 - 7.5) ** 2 + (y - 7.5) ** 2 < 56 else 0))
        scene["settings"]["loadingCanvas"] = "wait"
        scene["fonts"] = []
        scene["spriteSheets"] = [{"name": "lamps", "texture": "textures/lamps.png", "bitDepth": 4, "cellWidth": 16,
                                  "cellHeight": 16, "anims": [{"name": "turn", "firstFrame": 1, "frameCount": 4,
                                                               "frameDuration": 2, "loop": True}]}]
        image = dict(sheet="lamps", cell=0, anim="turn")
        scene["canvases"] = [{"name": "wait", "visible": True, "sortOrder": 0, "defaultFont": None, "elements": [
            element("box", "behind", [40, 40, 100, 80]),
            element("image", "small", [50, 50, 16, 16], **image), element("image", "large", [80, 60, 40, 40], **image)]}]
        # For a load long enough to see the whole animation. Noise, because the disc has the files packed.
        with wave.open(os.path.join(project, "sounds", "noise.wav"), "wb") as wav:
            wav.setparams((1, 2, 22050, 0, "NONE", None))
            wav.writeframes(random.Random(1).randbytes(2 * 22050 * 8))
        scene["objects"][0]["components"] = [{"type": "audio", "clip": "sounds/noise.wav", "clipName": "noise",
                                              "sampleRate": 22050, "loop": False, "defaultVolume": 100,
                                              "trimLeadingSilence": False}]
        path = os.path.join(project, "loadinganim.scene")
        json.dump(scene, open(path, "w"))
        subprocess.run([cli, "build", path, "--project", project, "-o", out], check=True)
    os.remove(os.path.join(out, "psxsplash.bin"))


if __name__ == "__main__":
    main()
