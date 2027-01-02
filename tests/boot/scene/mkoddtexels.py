#!/usr/bin/env python3
"""Writes the scene of the odd texel check and builds fixture-oddtexels/.

usage: tests/boot/scene/mkoddtexels.py <splashpack-cli> <out dir>

The sheet has four cells of 13 x 13, so the second one starts at an odd U. The colour of a texel says
where it is: oddtexels_look.lua has the same rule.
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile

from scenepng import empty_scene, png


def texel(x, y):
    i = (x + 3 * y + 5 * (x // 13)) % 13
    return [v << 3 | v >> 2 for v in (2 * i + 4, 7 * i % 13 * 2 + 3, 5 * i % 13 * 2 + 3)] + [255]


def main():
    cli, out = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    here = os.path.dirname(os.path.abspath(__file__))
    scene = empty_scene()
    with tempfile.TemporaryDirectory() as project:
        for d in ("scripts", "textures"):
            os.mkdir(os.path.join(project, d))
        shutil.copy(os.path.join(here, "scripts", "oddtexels.lua"), os.path.join(project, "scripts"))
        png(os.path.join(project, "textures", "cells.png"), 52, 13, texel)
        scene["spriteSheets"] = [{"name": "cells", "texture": "textures/cells.png", "bitDepth": 4, "cellWidth": 13,
                                  "cellHeight": 13, "anims": []}]
        scene["canvases"] = [{"name": "hud", "visible": True, "sortOrder": 0, "defaultFont": None, "elements": [
            {"type": "image", "name": "cell%d" % c, "visible": True, "rect": [20 + 20 * c, 20, 13, 13],
             "anchorMin": [0, 0], "anchorMax": [0, 0], "color": [0.502, 0.502, 0.502], "sheet": "cells", "cell": c}
            for c in range(3)]}]
        scene["objects"][0]["components"] = [{"type": "script", "lua": "scripts/oddtexels.lua"}]
        path = os.path.join(project, "oddtexels.scene")
        json.dump(scene, open(path, "w"))
        subprocess.run([cli, "build", path, "--project", project, "-o", out], check=True)
    os.remove(os.path.join(out, "psxsplash.bin"))


if __name__ == "__main__":
    main()
