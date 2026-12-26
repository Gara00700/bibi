#!/usr/bin/env python3
"""A video overview of BIBI: the simulator's screens inside a drawn keychain,
chapter by chapter, with captions.

    BIBI_SIM_KEEP_FRAMES=1 python3 firmware/tools/sim/build.py <scenes…>
    python3 firmware/tools/sim/make_overview.py out.mp4

Needs Pillow and imageio-ffmpeg (it brings its own ffmpeg). The scenes it
uses are listed in CHAPTERS; their raw frames stay in firmware/tools/sim/out/
when the simulator runs with BIBI_SIM_KEEP_FRAMES=1.
"""

import math
import subprocess
import sys
from pathlib import Path

import imageio_ffmpeg
from PIL import Image, ImageDraw, ImageFilter, ImageFont

OUT = Path(__file__).resolve().parent / "out"
PREVIEW = Path(__file__).resolve().parents[3] / "docs" / "preview"
W, H, FPS = 1280, 720, 25
SCREEN = 400                       # the round screen in the video, pixels
DEVICE_CX, DEVICE_CY = 372, 392    # its centre
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
FONT_BOLD = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
FADE = 8                           # frames of cross-fade between chapters

# (title, caption, [(scene, seconds or None for every frame once)])
CHAPTERS = [
    ("Биби", "Брелок для двоих с живым питомцем на круглом экране.", [("home", 3.2)]),
    ("Питомец живёт", "Радуется, влюбляется, удивляется и засыпает. Встряхнёшь — закружится голова.",
     [("happy", 2.0), ("love", 2.2), ("curious", 2.0), ("dizzy", 2.2), ("sleepy", 2.2)]),
    ("Новый питомец", "Выбираешь, кто вылупится, стучишь по яйцу и даёшь имя.",
     [("choose-species", 2.0), ("egg", None), ("hatch", None), ("name", 1.8), ("name-letters", 1.6)]),
    ("Пять видов и гены", "Щенок, котёнок, лисёнок, зайчик и панда. Породы, редкие окрасы и даже такса.",
     [("species-dog", 1.1), ("species-cat", 1.1), ("species-fox", 1.1), ("species-bunny", 1.1),
      ("species-panda", 1.1), ("zoo-17", 1.1), ("zoo-18", 1.1), ("zoo-19", 1.3), ("taksa-red", 1.6)]),
    ("Паспорт и альбом", "Порода, окрас, характер и редкость. Альбом собирает всё, что выпало.",
     [("passport", 2.2), ("album-colors", 2.0), ("album-breeds", 1.8)]),
    ("Забота", "Свайп вверх — круг ухода: еда, мытьё, лечение, сон и воспитание.",
     [("popin-care", None), ("care", 0.8), ("eating", None), ("bath", None), ("sick", 1.4), ("healed", None)]),
    ("Комнаты и погода", "Лес, пляж, зима, космос, кафе. Небо идёт по времени суток, дождь — по датчику влажности.",
     [("room-home", 1.2), ("room-forest", 1.2), ("room-beach", 1.2), ("room-snow", 1.2), ("room-space", 1.2),
      ("room-cafe", 1.2), ("room-forest-night", 1.6), ("room-park-rain", 1.6), ("room-home-night", 2.0)]),
    ("Магазин и наряды", "Монеты за игры и заботу: еда, одежда, мебель и особые яйца.",
     [("shop", 1.4), ("shop-hat", 1.4), ("shop-egg", 1.4), ("shop-furniture", 1.4), ("wear-crown", 1.8),
      ("wear-glasses", 1.8)]),
    ("Десять игр", "Касания и наклон брелока: «Ловля», «Рыбалка», «Лабиринт», «Змейка», «Прыжки», «Прятки»…",
     [("popin-games", None), ("games", 0.8), ("catch", 3.2), ("game-fishing", None), ("game-maze", None),
      ("game-snake", None), ("game-hide", None), ("game-bubbles", None)]),
    ("Для пары", "В гости друг к другу, предложение, свадьба и общий питомец с семейным древом.",
     [("visit", None), ("proposal", 2.0), ("wedding", None), ("tree-grandparents", 2.6), ("catch-together", None)]),
    ("Вместе", "Свайп вниз: держаться за руки на расстоянии, рисовать пальцем, делиться настроением.",
     [("together-menu", 2.0), ("together-hand", 1.4), ("together-hand-partner", 2.2), ("together-draw", 1.8),
      ("together-mood", 2.2)]),
    ("Фото от половинки", "Фото прилетает прямо на брелок, реакция — одним касанием.",
     [("reactions", 2.6), ("notice-reaction", 3.0)]),
    ("Зарядка", "Шнур, бегущая энергия и батарейка. А когда заряда мало, брелок попросит зарядку.",
     [("power-plugged", None), ("power-full", None), ("power-low", None)]),
    ("Обновляется сам", "Новая прошивка приходит по воздуху, питомец в каске за работой.", [("update", None)]),
    ("И на телефоне", "Сайт: оба питомца, настроение, рисунки, фото и даты.", [("@web", 5.0)]),
    ("Биби", "Всегда рядом.", [("idle", 3.6)]),
]


def font(size, bold=False):
    return ImageFont.truetype(FONT_BOLD if bold else FONT, size)


def frames_of(scene):
    folder = OUT / scene
    files = sorted(folder.glob("*.rgb565"))
    if not files:
        sys.exit(f"No frames for {scene}: run the simulator with BIBI_SIM_KEEP_FRAMES=1")
    return files


def load(path):
    return Image.frombytes("RGB", (466, 466), path.read_bytes(), "raw", "BGR;16")


# ------------------------------------------------------------------ the set

def background():
    image = Image.new("RGB", (W, H))
    pixels = image.load()
    for y in range(H):
        for x in range(W):
            d = math.hypot((x - DEVICE_CX) / W, (y - DEVICE_CY) / H)
            k = max(0.0, 1 - d * 1.6)
            pixels[x, y] = (int(14 + 26 * k), int(10 + 14 * k), int(22 + 34 * k))
    draw = ImageDraw.Draw(image)
    # Faint orbits around the keychain, as in its photo.
    for r, a in ((300, 26), (360, 18), (430, 12)):
        draw.ellipse((DEVICE_CX - r, DEVICE_CY - r * 0.9, DEVICE_CX + r, DEVICE_CY + r * 0.9),
                     outline=(60 + a, 44 + a, 80 + a), width=2)
    return image


def superellipse(cx, cy, a, b, n=2.7, steps=360):
    """A soft rounded shape, a little narrower at the top than at the bottom,
    like the keychain's case."""
    points = []
    for i in range(steps):
        t = 2 * math.pi * i / steps
        c, s = math.cos(t), math.sin(t)
        widen = 0.9 + 0.16 * (s + 1) / 2   # smooth from top to bottom
        x = cx + a * widen * math.copysign(abs(c) ** (2 / n), c)
        y = cy + b * math.copysign(abs(s) ** (2 / n), s)
        points.append((x, y))
    return points


def device_layers():
    """The keychain: what goes under the screen (shadow, body) and the bezel on top."""
    under = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    draw = ImageDraw.Draw(under)
    cx, cy = DEVICE_CX, DEVICE_CY + 12
    shadow = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    ImageDraw.Draw(shadow).ellipse((cx - 250, cy + 250, cx + 290, cy + 300), fill=(0, 0, 0, 150))
    under.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(18)))
    # The loop on top, then the side of the body, then its front.
    draw.rounded_rectangle((cx - 34, cy - 330, cx + 40, cy - 230), radius=26, fill=(196, 128, 168))
    draw.rounded_rectangle((cx - 40, cy - 334, cx + 30, cy - 236), radius=26, fill=(222, 156, 196))
    draw.polygon(superellipse(cx + 24, cy + 6, 258, 276), fill=(190, 112, 160))
    front = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    ImageDraw.Draw(front).polygon(superellipse(cx, cy, 258, 276), fill=(255, 255, 255, 255))
    gradient = Image.new("RGBA", (W, H))
    gd = ImageDraw.Draw(gradient)
    for y in range(H):
        k = min(1.0, max(0.0, (y - (cy - 282)) / 564))
        gd.line((0, y, W, y), fill=(int(245 - 20 * k), int(186 - 30 * k), int(218 - 18 * k), 255))
    under.alpha_composite(Image.composite(gradient, Image.new("RGBA", (W, H), (0, 0, 0, 0)), front.split()[3]))
    # Buttons on the right side.
    for y in (cy - 70, cy - 10):
        draw.rounded_rectangle((cx + 262, y, cx + 278, y + 40), radius=6, fill=(122, 76, 176))
    # The screen's bezel and its hollow.
    draw.ellipse((DEVICE_CX - SCREEN // 2 - 14, DEVICE_CY - SCREEN // 2 - 14,
                  DEVICE_CX + SCREEN // 2 + 14, DEVICE_CY + SCREEN // 2 + 14), fill=(16, 10, 18))
    glare = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    ImageDraw.Draw(glare).ellipse((cx - 190, cy - 262, cx - 40, cy - 206), fill=(255, 255, 255, 55))
    under.alpha_composite(glare.filter(ImageFilter.GaussianBlur(14)))
    mask = Image.new("L", (SCREEN, SCREEN), 0)
    ImageDraw.Draw(mask).ellipse((0, 0, SCREEN - 1, SCREEN - 1), fill=255)
    return under, mask


def caption_layer(index, title, caption, count):
    layer = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    draw = ImageDraw.Draw(layer)
    x = 720
    if index:
        draw.text((x, 196), f"{index:02d}", font=font(26, True), fill=(255, 138, 91))
    draw.text((x, 232), title, font=font(50, True), fill=(255, 244, 234))
    # Wrap the caption to the column.
    words, lines, line = caption.split(), [], ""
    body = font(27)
    for word in words:
        trial = (line + " " + word).strip()
        if draw.textlength(trial, font=body) > 500:
            lines.append(line)
            line = word
        else:
            line = trial
    lines.append(line)
    for i, text in enumerate(lines):
        draw.text((x, 310 + i * 40), text, font=body, fill=(196, 180, 190))
    # Progress dots at the bottom.
    for i in range(count):
        cx = x + i * 22
        draw.ellipse((cx, 640, cx + 10, 650), fill=(255, 138, 91) if i == index else (70, 56, 80))
    return layer


def web_layer():
    """The web app's screenshots in a phone, for the "on the phone" chapter."""
    sheet = Image.open(PREVIEW / "web-pets.png").convert("RGB")
    phone = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    shots = [sheet.crop((410, 0, 800, 760)), sheet.crop((820, 0, 1210, 760))]
    for i, shot in enumerate(shots):
        shot = shot.resize((250, 487))
        x, y = DEVICE_CX - 280 + i * 290, 140
        ImageDraw.Draw(phone).rounded_rectangle((x - 12, y - 12, x + 262, y + 499), radius=34, fill=(28, 22, 30))
        m = Image.new("L", shot.size, 0)
        ImageDraw.Draw(m).rounded_rectangle((0, 0, 249, 486), radius=24, fill=255)
        phone.paste(shot, (x, y), m)
    return phone


# ------------------------------------------------------------------ frames

def chapter_frames(steps):
    """Screen images for one chapter, in order."""
    for scene, seconds in steps:
        if scene == "@web":
            for _ in range(int(seconds * FPS)):
                yield "@web"
            continue
        files = frames_of(scene)
        total = len(files) if seconds is None else int(seconds * FPS)
        if seconds is None or len(files) > 12:
            # Animated: play through, looping if the chapter wants it longer.
            for i in range(total):
                yield files[i % len(files)]
        else:
            # A still screen: hold its last frame.
            for _ in range(total):
                yield files[-1]


def main():
    target = Path(sys.argv[1] if len(sys.argv) > 1 else "bibi-overview.mp4")
    base = background()
    under, mask = device_layers()
    web = web_layer()
    command = [imageio_ffmpeg.get_ffmpeg_exe(), "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24",
               "-s", f"{W}x{H}", "-r", str(FPS), "-i", "-", "-c:v", "libx264", "-pix_fmt", "yuv420p",
               "-preset", "medium", "-crf", "20", "-movflags", "+faststart", str(target)]
    encoder = subprocess.Popen(command, stdin=subprocess.PIPE)
    previous = None
    cache = {}
    written = 0
    for index, (title, caption, steps) in enumerate(CHAPTERS):
        text = caption_layer(index, title, caption, len(CHAPTERS))
        stage = base.convert("RGBA")
        stage.alpha_composite(under)
        for n, source in enumerate(chapter_frames(steps)):
            frame = base.convert("RGBA")
            if source == "@web":
                frame.alpha_composite(web)
            else:
                frame = stage.copy()
                screen = cache.get(source)
                if screen is None:
                    screen = load(source).resize((SCREEN, SCREEN), Image.LANCZOS)
                    cache = {source: screen}
                frame.paste(screen, (DEVICE_CX - SCREEN // 2, DEVICE_CY - SCREEN // 2), mask)
            # The caption slides in at the start of a chapter.
            shift = max(0, 40 - n * 5)
            moved = Image.new("RGBA", (W, H), (0, 0, 0, 0))
            moved.alpha_composite(text, (shift, 0))
            if shift:
                moved.putalpha(moved.split()[3].point(lambda a, k=n: a * min(1.0, k / 8)))
            frame.alpha_composite(moved)
            rgb = frame.convert("RGB")
            if previous is not None and n < FADE:
                rgb = Image.blend(previous, rgb, (n + 1) / (FADE + 1))
            encoder.stdin.write(rgb.tobytes())
            written += 1
            last = rgb
        previous = last
        print(f"{index + 1:2d}/{len(CHAPTERS)} {title}: {written / FPS:.1f} s", flush=True)
    encoder.stdin.close()
    encoder.wait()
    print(f"Wrote {target}: {written / FPS:.1f} s")


if __name__ == "__main__":
    main()
