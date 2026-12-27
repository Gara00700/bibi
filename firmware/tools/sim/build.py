#!/usr/bin/env python3
"""Build the desktop preview of the BIBI screen and render scenes to PNG.

    python3 firmware/tools/sim/build.py [scene ...]

Needs the LVGL sources that the firmware build downloads into
firmware/managed_components (run `pio run` once), a C compiler and Pillow.
CC defaults to `python3 -m ziglang cc` (pip install ziglang pillow).
Output: firmware/tools/sim/out/<scene>.png and animated <scene>.gif.
"""

import concurrent.futures
import os
import shlex
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
FIRMWARE = HERE.parents[1]
LVGL = FIRMWARE / "managed_components" / "lvgl__lvgl"
APP = FIRMWARE / "components" / "user_app"
BUILD = HERE / "build"
OUT = HERE / "out"
CC = shlex.split(os.environ.get("CC", f"{sys.executable} -m ziglang cc"))
FLAGS = ["-O2", "-g0", "-DLV_CONF_INCLUDE_SIMPLE", "-DBIBI_SIMULATOR", f"-I{HERE}", f"-I{LVGL}",
         f"-I{APP}", "-w"]
# UI sources that only depend on LVGL.
APP_SOURCES = ["icons.cpp", "together.cpp", "power_fx.cpp", "update_fx.cpp", "reaction_art.c", "ui.cpp",
               "photo_reactions.cpp", "bibi_font_16.c", "bibi_font_20.c", "bibi_font_26.c",
               "home_art.c", "home_gfx.cpp", "home_actor.cpp", "home_life.cpp", "home_scene.cpp", "home_prologue.cpp",
               "home_view.cpp", "home_shop.cpp"]


def compile_one(source: Path, object_file: Path, cpp=False):
    # App objects also depend on the app's headers (sprite numbers in home_art.h
    # change when art is added), so a newer header rebuilds them.
    newest = source.stat().st_mtime
    if source.parent == APP:
        newest = max([newest] + [h.stat().st_mtime for h in APP.glob("*.h")])
    if object_file.exists() and object_file.stat().st_mtime > newest:
        return object_file
    object_file.parent.mkdir(parents=True, exist_ok=True)
    command = CC[:-1] + ["c++" if cpp else "cc"] if CC[-1] == "cc" else CC
    extra = ["-std=c++17"] if cpp else ["-std=gnu11"]
    subprocess.run(command + FLAGS + extra + ["-c", str(source), "-o", str(object_file)], check=True)
    return object_file


def main():
    if not LVGL.is_dir():
        sys.exit("Run `pio run -d firmware -e bibi` once to download LVGL.")
    lvgl_sources = [path for path in (LVGL / "src").rglob("*.c")
                    if "libs" not in path.relative_to(LVGL / "src").parts[:1]
                    or path.relative_to(LVGL / "src").parts[1] == "qrcode"]
    jobs = []
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        for source in lvgl_sources:
            target = BUILD / "lvgl" / source.relative_to(LVGL).with_suffix(".o")
            jobs.append(pool.submit(compile_one, source, target))
        for name in APP_SOURCES:
            source = APP / name
            jobs.append(pool.submit(compile_one, source, BUILD / "app" / (name + ".o"), name.endswith(".cpp")))
        jobs.append(pool.submit(compile_one, HERE / "sim_main.cpp", BUILD / "sim_main.o", True))
        objects = [job.result() for job in jobs]
    binary = BUILD / "bibi_sim"
    link = CC[:-1] + ["c++"] if CC[-1] == "cc" else CC
    subprocess.run(link + [str(o) for o in objects] + ["-o", str(binary), "-lm"], check=True)
    OUT.mkdir(exist_ok=True)
    subprocess.run([str(binary), str(OUT), *sys.argv[1:]], check=True)
    to_images()


def to_images():
    """Convert raw RGB565 frames to PNG/GIF with the round mask of the panel."""
    from PIL import Image, ImageDraw
    mask = Image.new("L", (466, 466), 0)
    ImageDraw.Draw(mask).ellipse((0, 0, 465, 465), fill=255)
    for folder in sorted(path for path in OUT.iterdir() if path.is_dir()):
        frames = []
        for raw in sorted(folder.glob("*.rgb565")):
            data = raw.read_bytes()
            image = Image.frombytes("RGB", (466, 466), data, "raw", "BGR;16")
            round_image = Image.new("RGB", (466, 466), (24, 24, 28))
            round_image.paste(image, (0, 0), mask)
            frames.append(round_image)
            # BIBI_SIM_KEEP_FRAMES=1 keeps the raw frames for tools that need every
            # frame in full colour (the overview video).
            if not os.environ.get("BIBI_SIM_KEEP_FRAMES"):
                raw.unlink()
        if not frames:
            continue
        frames[len(frames) // 2].save(OUT / f"{folder.name}.png")
        frames[0].save(OUT / f"{folder.name}.gif", save_all=True, append_images=frames[1:],
                       duration=40, loop=0, optimize=False)
        if not os.environ.get("BIBI_SIM_KEEP_FRAMES"):
            folder.rmdir()
        print(f"{folder.name}: {len(frames)} frames")


if __name__ == "__main__":
    main()
