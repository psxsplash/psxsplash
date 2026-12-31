#!/usr/bin/env python3
"""Writes the scenes of the field of view boot check and builds fixture-fov/.

usage: tests/boot/scene/mkfov.py <splashpack-cli> <out dir>

Each scene is cutscene.scene with a cutscene keying the camera's H to 500 and a
script that checks the H the scene starts with; the ones that leave through a
Fixed camera (H 400) add one, its bake in bakes/ (made with the editor's Bake).
"""
import copy
import json
import os
import subprocess
import sys

# (the scene's projectionH, the H it must start with, what it does before leaving)
SCENES = [
    (None, 120, "seth"),     # default; a script sets 200
    (None, 200, None),       # default after default: the script's H is kept
    (300, 300, "fixed"),     # the scene's value wins over it
    (None, 120, None),       # leaving a value, a Fixed camera active
    (250, 250, "cutscene"),
    (None, 120, None),       # leaving a value, a cutscene Camera H active
    (350, 350, "fixed"),
    (90, 90, "cutscene"),    # a value after a Fixed camera
    (300, 300, None),        # a value after a cutscene Camera H
]


def main():
    cli, out = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    here = os.path.dirname(os.path.abspath(__file__))
    base = json.load(open(os.path.join(here, "cutscene.scene")))
    def no_scripts(objects):
        # cutscene.scene's own check is not this one.
        for o in objects:
            o["components"] = [c for c in o["components"] if c["type"] != "script"]
            no_scripts(o.get("children", []))

    no_scripts(base["objects"])
    fixed = {
        "name": "Fixed", "active": True,
        "transform": {"position": [0, 2, -6], "rotation": [0, 0, 0, 1], "scale": [1, 1, 1]},
        "components": [{"type": "fixedCamera", "h": 400, "layers": 0, "bakeQuality": "ps1", "bitDepth": 8,
                        "bake": "bakes/fov_fixed-Fixed.bgbake"}],
        "children": [],
    }
    base["cutscenes"] = [{"name": "zoom", "durationFrames": 90, "audioEvents": [], "tracks": [
        {"type": "cameraH", "keyframes": [{"frame": 0, "value": [500, 0, 0]}, {"frame": 90, "value": [500, 0, 0]}]}]}]
    check = open(os.path.join(here, "scripts", "fov_check.lua")).read()
    paths, scripts = [], []
    try:
        for i, (packed, expect, leave) in enumerate(SCENES):
            script = os.path.join(here, "scripts", "fov_%d.lua" % i)
            scripts.append(script)
            with open(script, "w") as f:
                f.write("local index, expect, leave, last = %d, %d, %s, %s\n" % (
                    i, expect, '"%s"' % leave if leave else "nil", "true" if i == len(SCENES) - 1 else "false"))
                f.write(check)
            scene = copy.deepcopy(base)
            if leave == "fixed":
                scene["objects"].append(copy.deepcopy(fixed))
            # An object's script: psxsplash calls onUpdate on those only.
            scene["objects"].append({
                "name": "Check", "active": True,
                "transform": {"position": [0, 0, 0], "rotation": [0, 0, 0, 1], "scale": [1, 1, 1]},
                "components": [{"type": "script", "lua": "scripts/fov_%d.lua" % i}], "children": [],
            })
            if packed:
                scene["settings"]["projectionH"] = packed
            path = os.path.join(here, "fov_%d.scene" % i)
            paths.append(path)
            with open(path, "w") as f:
                json.dump(scene, f, indent=1)
        subprocess.run([cli, "build"] + paths + ["-o", out], check=True)
    finally:
        for p in paths + scripts:
            if os.path.exists(p):
                os.remove(p)


if __name__ == "__main__":
    main()
