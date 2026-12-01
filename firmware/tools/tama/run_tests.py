#!/usr/bin/env python3
"""Compile and run the host tests for the pet rules, the shop and the shared puppy.

    python3 firmware/tools/tama/run_tests.py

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

with tempfile.TemporaryDirectory() as folder:
    binary = Path(folder) / "test_tama"
    subprocess.run([*CXX, "-std=c++17", "-O1", "-Wall", "-Wextra", f"-I{APP}",
                    str(HERE / "test_tama.cpp"), *(str(APP / name) for name in ("tama.cpp", "genes.cpp", "shop.cpp", "family.cpp", "album.cpp", "goals.cpp")),
                    "-o", str(binary)], check=True)
    sys.exit(subprocess.run([str(binary)]).returncode)
