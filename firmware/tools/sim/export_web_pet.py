#!/usr/bin/env python3
"""Render the puppy for the web app with the desktop preview.

    python3 firmware/tools/sim/export_web_pet.py

Writes web/dist/pet-idle.webp, pet-happy.webp and pet-love.webp: the round
keychain screen as it looks on BIBI, so the web app shows the same puppy.
"""

import subprocess
import sys
from pathlib import Path

from PIL import Image, ImageDraw

HERE = Path(__file__).resolve().parent
WEB = HERE.parents[2] / "web" / "dist"
SCENES = {"idle": "pet-idle", "happy": "pet-happy", "love": "pet-love"}

subprocess.run([sys.executable, str(HERE / "build.py"), *SCENES], check=True)
mask = Image.new("L", (466, 466), 0)
ImageDraw.Draw(mask).ellipse((0, 0, 465, 465), fill=255)
for scene, name in SCENES.items():
    frame = Image.open(HERE / "out" / f"{scene}.png").convert("RGB")
    round_frame = Image.new("RGBA", (466, 466), (0, 0, 0, 0))
    round_frame.paste(frame, (0, 0), mask)
    round_frame.resize((360, 360), Image.LANCZOS).save(WEB / f"{name}.webp", quality=88, method=6)
    print(WEB / f"{name}.webp", (WEB / f"{name}.webp").stat().st_size // 1024, "KB")
