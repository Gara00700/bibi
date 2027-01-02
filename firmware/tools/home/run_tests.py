#!/usr/bin/env python3
"""Compile and run the host tests for the flat (life, stories, prologue, drawing).

    python3 firmware/tools/home/run_tests.py

CXX defaults to `python3 -m ziglang c++` (pip install ziglang).
"""
import os
import shlex
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1] / "components" / "user_app"
CXX = shlex.split(os.environ.get("CXX", f"{sys.executable} -m ziglang c++"))
CC = shlex.split(os.environ.get("CC", f"{sys.executable} -m ziglang cc"))

with tempfile.TemporaryDirectory() as folder:
    art = Path(folder) / "home_art.o"
    subprocess.run([*CC, "-O1", "-c", str(APP / "home_art.c"), "-o", str(art)], check=True)
    binary = Path(folder) / "test_home"
    subprocess.run([*CXX, "-std=c++17", "-O1", "-Wall", "-Wextra", f"-I{APP}", str(HERE / "test_home.cpp"),
                    *(str(APP / n) for n in ("home_gfx.cpp", "home_actor.cpp", "home_shop.cpp", "home_life.cpp", "home_scene.cpp",
                                             "home_prologue.cpp")),
                    str(art), "-o", str(binary)], check=True)
    sys.exit(subprocess.run([str(binary)]).returncode)
