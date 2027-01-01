#!/usr/bin/env python3
"""Writes the two scenes of the loading screen language check and builds fixture-loadinglanguage/.

usage: tests/boot/scene/mkloadinglanguage.py <splashpack-cli> <out dir>

The texts of each language are as long as its number in LENGTHS, which is what
loadinglanguage_look.lua measures. "de" has no texts: it shows the default's.
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile

LENGTHS = [("en", 2), ("fr", 5), ("it", 3), ("de", 0)]


def text(name, y, key, **more):
    return {"type": "text", "name": name, "visible": True, "rect": [40, y, 200, 16], "anchorMin": [0, 0],
            "anchorMax": [0, 0], "color": [1, 1, 1], "text": "own text", "textKey": key, "font": None, **more}


def main():
    cli, out = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    here = os.path.dirname(os.path.abspath(__file__))
    base = json.load(open(os.path.join(here, "textalign.scene")))
    with tempfile.TemporaryDirectory() as project:
        shutil.copytree(os.path.join(here, "fonts"), os.path.join(project, "fonts"))
        os.mkdir(os.path.join(project, "scripts"))
        shutil.copy(os.path.join(here, "scripts", "loadinglanguage_check.lua"), os.path.join(project, "scripts"))
        json.dump({"languages": [{"id": i, "name": i} for i, _ in LENGTHS],
                   "strings": {"wait": {i: "H" * n for i, n in LENGTHS},
                               "blocks": {i: "a" * n for i, n in LENGTHS}}},
                  open(os.path.join(project, "strings.json"), "w"))
        scene = dict(base)
        scene["settings"] = dict(base["settings"], loadingCanvas="wait")
        scene["canvases"] = [{"name": "wait", "visible": True, "sortOrder": 0, "defaultFont": None, "elements": [
            {"type": "box", "name": "line", "visible": True, "rect": [40, 20, 100, 2], "anchorMin": [0, 0],
             "anchorMax": [0, 0], "color": [0, 0, 1]},
            text("system", 40, "wait"), text("centre", 60, "wait", align="center"),
            text("font", 80, "blocks", font="blocks")]}]
        scene["objects"][0]["components"] = [{"type": "script", "lua": "scripts/loadinglanguage_check.lua"}]
        paths = []
        for i in range(2):
            paths.append(os.path.join(project, "loadinglanguage_%d.scene" % i))
            json.dump(scene, open(paths[-1], "w"))
        subprocess.run([cli, "build"] + paths + ["--project", project, "-o", out], check=True)
    os.remove(os.path.join(out, "psxsplash.bin"))


if __name__ == "__main__":
    main()
