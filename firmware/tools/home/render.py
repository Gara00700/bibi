#!/usr/bin/env python3
"""Preview the flat on a computer: builds tools/home/day.cpp and renders
stories, a fast day and wake-ups to PNG, GIF and MP4 at the keychain's scale
(466 px round), with the speech bubbles and labels the device draws.

    python3 firmware/tools/home/render.py plan [YYYY-MM-DD]
    python3 firmware/tools/home/render.py story <name> [YYYY-MM-DD]
    python3 firmware/tools/home/render.py fast [YYYY-MM-DD]
    python3 firmware/tools/home/render.py wake [YYYY-MM-DD]
"""
import datetime as dt
import os
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

HERE = Path(__file__).resolve().parent
FW = HERE.parents[1]
APP = FW / "components" / "user_app"
OUT = HERE / "out"
CXX = shlex.split(os.environ.get("CXX", f"{sys.executable} -m ziglang c++"))
CC = shlex.split(os.environ.get("CC", f"{sys.executable} -m ziglang cc"))
FONT = FW / "managed_components" / "lvgl__lvgl" / "tests" / "micropy_test" / "font_montserrat_24.ttf"


def build():
    OUT.mkdir(exist_ok=True)
    obj = OUT / "home_art.o"
    if not obj.exists() or obj.stat().st_mtime < (APP / "home_art.c").stat().st_mtime:
        subprocess.run(CC + ["-c", str(APP / "home_art.c"), "-O1", "-o", str(obj)], check=True)
    binary = OUT / "day"
    subprocess.run(CXX + ["-std=c++17", "-O2", "-Wall", "-Wextra", f"-I{APP}", str(HERE / "day.cpp")] +
                   [str(APP / n) for n in ("home_gfx.cpp", "home_actor.cpp", "home_shop.cpp", "home_life.cpp", "home_scene.cpp", "home_prologue.cpp")] +
                   [str(obj), "-o", str(binary)], check=True)
    return binary


def epoch(date, hour=0):
    d = dt.datetime.strptime(date, "%Y-%m-%d").replace(hour=hour)
    return int((d - dt.datetime(1970, 1, 1)).total_seconds())


def font(size):
    try:
        return ImageFont.truetype(str(FONT), size)
    except OSError:
        return ImageFont.load_default()


def decorate(folder, fps, name, label=True):
    meta = {}
    for line in (folder / "meta.txt").read_text().splitlines():
        parts = line.split("\t")
        meta[int(parts[0])] = dict(p.split("=", 1) for p in parts[1:])
    mask = Image.new("L", (466, 466), 0)
    ImageDraw.Draw(mask).ellipse((0, 0, 465, 465), fill=255)
    f_small, f_bubble = font(17), font(20)
    frames = []
    for ppm in sorted(folder.glob("*.ppm")):
        i = int(ppm.stem)
        im = Image.open(ppm).resize((465, 465), Image.NEAREST)
        canvas = Image.new("RGB", (466, 466), (0, 0, 0))
        canvas.paste(im, (0, 0))
        d = ImageDraw.Draw(canvas)
        m = meta.get(i, {})
        if "bubble" in m:
            x, y, text = m["bubble"].split(",", 2)
            x, y = int(x) * 3, int(y) * 3
            w = d.textlength(text, font=f_bubble)
            bx0 = max(60, min(466 - 60 - w - 24, x - w / 2 - 12))
            by1 = max(70, y - 10)
            d.rounded_rectangle((bx0, by1 - 38, bx0 + w + 24, by1), 14, fill=(255, 248, 238), outline=(42, 28, 34), width=3)
            d.polygon([(x - 7, by1 - 2), (x + 7, by1 - 2), (x, by1 + 10)], fill=(255, 248, 238))
            d.text((bx0 + 12, by1 - 32), text, font=f_bubble, fill=(42, 28, 34))
        if "note" in m:
            x, y, w_, h_ = (int(v) * 3 for v in m["note"].split(","))
            f_note, f_sign = font(19), font(16)
            t1, t2 = "Всё для тебя, любимая", "Твой Игорь"
            d.text((x + w_ / 2 - d.textlength(t1, font=f_note) / 2, y + 16), t1, font=f_note, fill=(84, 40, 52))
            d.text((x + w_ - 16 - d.textlength(t2, font=f_sign), y + 50), t2, font=f_sign, fill=(150, 70, 90))
        if label and "room" in m:
            t = f"{m.get('time', '')}  {m.get('room', '')}"
            w = d.textlength(t, font=f_small)
            d.rounded_rectangle((233 - w / 2 - 12, 22, 233 + w / 2 + 12, 50), 13, fill=(20, 16, 22))
            d.text((233 - w / 2, 26), t, font=f_small, fill=(255, 244, 234))
        out = Image.new("RGB", (466, 466), (24, 24, 28))
        out.paste(canvas, (0, 0), mask)
        frames.append(out)
        ppm.unlink()
    if not frames:
        return
    frames[len(frames) // 2].save(OUT / f"{name}.png")
    # A contact sheet of 16 moments for reviews.
    sheet = Image.new("RGB", (466 * 4, 466 * 4), (24, 24, 28))
    for k in range(16):
        sheet.paste(frames[min(len(frames) - 1, k * len(frames) // 16)], ((k % 4) * 466, (k // 4) * 466))
    sheet.resize((1100, 1100)).save(OUT / f"{name}_sheet.png")
    frames[0].save(OUT / f"{name}.gif", save_all=True, append_images=frames[1:], duration=int(1000 / fps), loop=0)
    try:
        import imageio_ffmpeg
        ffmpeg = imageio_ffmpeg.get_ffmpeg_exe()
        tmp = OUT / f"_{name}"
        tmp.mkdir(exist_ok=True)
        for k, fr in enumerate(frames):
            fr.save(tmp / f"{k:05d}.png")
        subprocess.run([ffmpeg, "-y", "-loglevel", "error", "-framerate", str(fps), "-i", str(tmp / "%05d.png"),
                        "-pix_fmt", "yuv420p", "-vf", "scale=466:466", str(OUT / f"{name}.mp4")], check=True)
        shutil.rmtree(tmp)
    except ImportError:
        pass
    print(f"{name}: {len(frames)} frames -> {OUT / name}.gif")
    return frames


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else "plan"
    binary = build()
    if mode == "plan":
        date = sys.argv[2] if len(sys.argv) > 2 else "2026-12-28"
        subprocess.run([str(binary), "plan", str(epoch(date))], check=True)
    elif mode == "story":
        name = sys.argv[2]
        date = sys.argv[3] if len(sys.argv) > 3 else "2026-12-28"
        folder = OUT / f"story_{name}"
        shutil.rmtree(folder, ignore_errors=True)
        subprocess.run([str(binary), "story", str(folder), str(epoch(date)), name, "12"], check=True)
        decorate(folder, 12, f"story_{name}")
        shutil.rmtree(folder, ignore_errors=True)
    elif mode == "fast":
        date = sys.argv[2] if len(sys.argv) > 2 else "2026-12-28"
        folder = OUT / "fast_day"
        shutil.rmtree(folder, ignore_errors=True)
        subprocess.run([str(binary), "fast", str(folder), str(epoch(date)), "120"], check=True)
        decorate(folder, 10, "fast_day")
        shutil.rmtree(folder, ignore_errors=True)
    elif mode == "prologue":
        variant = sys.argv[2] if len(sys.argv) > 2 else "auto"
        key = len(sys.argv) > 3 and sys.argv[3] == "key"
        name = f"prologue_{variant}" + ("_key" if key else "")
        folder = OUT / name
        shutil.rmtree(folder, ignore_errors=True)
        subprocess.run([str(binary), "prologue", str(folder), variant] + (["key"] if key else []), check=True)
        decorate(folder, 12, name, label=False)
        shutil.rmtree(folder, ignore_errors=True)
    elif mode == "command":
        names = ["kiss", "hug", "tea", "tidy", "dance", "joke", "walk", "tea_call", "tickle", "heart"]
        cmd = names.index(sys.argv[2])
        actor = int(sys.argv[3]) if len(sys.argv) > 3 else 1
        when = sys.argv[4] if len(sys.argv) > 4 else "2026-12-29 20:30"
        d = dt.datetime.strptime(when, "%Y-%m-%d %H:%M")
        start = int((d - dt.datetime(1970, 1, 1)).total_seconds())
        name = f"command_{sys.argv[2]}"
        folder = OUT / name
        shutil.rmtree(folder, ignore_errors=True)
        subprocess.run([str(binary), "command", str(folder), str(start), str(cmd), str(actor)], check=True)
        decorate(folder, 12, name)
        shutil.rmtree(folder, ignore_errors=True)
    elif mode == "wake":
        date = sys.argv[2] if len(sys.argv) > 2 else "2026-12-28"
        folder = OUT / "wake"
        shutil.rmtree(folder, ignore_errors=True)
        subprocess.run([str(binary), "wake", str(folder), str(epoch(date)), "10"], check=True)
        frames = decorate(folder, 1, "wake")
        if frames:
            sheet = Image.new("RGB", (466 * 5, 466 * 2), (24, 24, 28))
            for k, fr in enumerate(frames[:10]):
                sheet.paste(fr, ((k % 5) * 466, (k // 5) * 466))
            sheet.save(OUT / "wake_sheet.png")
        shutil.rmtree(folder, ignore_errors=True)


if __name__ == "__main__":
    main()
