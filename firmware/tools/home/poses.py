#!/usr/bin/env python3
"""Render the pose sheet (tools/home/poses.cpp) to out/poses.png."""
import os, shlex, subprocess, sys
from pathlib import Path
from PIL import Image
HERE = Path(__file__).resolve().parent
APP = HERE.parents[1] / "components" / "user_app"
OUT = HERE / "out"
OUT.mkdir(exist_ok=True)
CXX = shlex.split(os.environ.get("CXX", f"{sys.executable} -m ziglang c++"))
CC = shlex.split(os.environ.get("CC", f"{sys.executable} -m ziglang cc"))
binary = OUT / "poses"
subprocess.run(CC + ["-c", str(APP / "home_art.c"), "-O1", "-o", str(OUT / "home_art.o")], check=True)
subprocess.run(CXX + ["-std=c++17", "-O1", "-Wall", f"-I{APP}", str(HERE / "poses.cpp"), str(APP / "home_gfx.cpp"),
                      str(APP / "home_actor.cpp"), str(APP / "home_shop.cpp"), str(OUT / "home_art.o"), "-o", str(binary)], check=True)
subprocess.run([str(binary), str(OUT)], check=True)
for ppm in sorted(OUT.glob("*.ppm")):
    Image.open(ppm).resize((465, 465), Image.NEAREST).save(ppm.with_suffix(".png"))
    ppm.unlink()
print("ok")
