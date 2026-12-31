#!/usr/bin/env python3
"""Render the web shop's lossless atlas after editing its firmware catalogue.

    CC=clang CXX=clang++ python3 firmware/tools/home/shop_previews.py

Uses Pillow and a C/C++ compiler. The 8 × 8 grid leaves space for all 64
possible item IDs. Each cell matches its item ID in the shared catalogue.
"""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

from PIL import Image

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1] / "components" / "user_app"
OUTPUT = HERE.parents[2] / "web" / "dist" / "house-items.webp"
TILE = 52
COLUMNS = 8
PIXELS = TILE * TILE * 3


def main():
    cc = shlex.split(os.environ.get("CC", "cc"))
    cxx = shlex.split(os.environ.get("CXX", "c++"))
    with tempfile.TemporaryDirectory() as folder:
        art = Path(folder) / "home_art.o"
        renderer = Path(folder) / "shop_previews"
        subprocess.run([*cc, "-c", str(APP / "home_art.c"), "-o", str(art)], check=True)
        sources = ("home_gfx.cpp", "home_actor.cpp", "home_shop.cpp", "home_life.cpp", "home_scene.cpp")
        subprocess.run([*cxx, "-std=c++17", "-O2", f"-I{APP}", str(HERE / "shop_previews.cpp"),
                        *(str(APP / source) for source in sources), str(art), "-o", str(renderer)], check=True)
        rgb = subprocess.check_output([renderer])
    count, remainder = divmod(len(rgb), PIXELS)
    if remainder or not 0 < count <= COLUMNS ** 2:
        raise ValueError("Unexpected shop preview output")
    side = COLUMNS * TILE
    atlas = Image.new("RGB", (side, side))
    for item in range(count):
        start = item * PIXELS
        preview = Image.frombytes("RGB", (TILE, TILE), rgb[start:start + PIXELS])
        atlas.paste(preview, (item % COLUMNS * TILE, item // COLUMNS * TILE))
    atlas.save(OUTPUT, lossless=True, method=6)
    print(f"{count} previews, {OUTPUT.stat().st_size} bytes")


if __name__ == "__main__":
    main()
