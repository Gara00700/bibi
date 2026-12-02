#!/usr/bin/env python3
"""Paint BIBI's pets and write them for the keychain.

    python3 firmware/tools/pet/make_pet_art.py [preview-folder]

Writes components/user_app/pet_art.c: for every species (dog, cat, fox,
bunny, panda) a head and a body, and every kind of ear and tail (see
genes::Ears and genes::Tail). Pieces are painted once at the grown-up size and
in grey: each pixel keeps its coverage, a shading tone and which colour region
it belongs to (fur, cream, pink, nose, markings), blended with the region under
it at soft edges. The keychain colours and patterns them from the pet's genes
and scales them down for the young stages (pet.cpp), so colours cost no flash.

Shading is a soft dome lit from the upper left, so the pets read as round and
furry on the AMOLED. Faces (eyes, brows, mouth) are drawn live by the firmware;
every head keeps the eyes, nose and mouth at the same spots for that.

Needs numpy, Pillow and lz4. Pieces are LZ4-compressed, one plane at a time.
"""

import json
import sys
from pathlib import Path

import lz4.block
import numpy as np
from PIL import Image

OUT = Path(__file__).resolve().parents[2] / "components" / "user_app" / "pet_art.c"
# The same pieces for the web app, which colours them with web/dist/pet.js.
WEB = Path(__file__).resolve().parents[3] / "web" / "dist"
SS = 3       # supersampling for anti-aliased edges
SCALE = 0.9  # painted coordinates to pixels of a grown-up pet
LIGHT = np.array([-0.45, -0.7, 0.95])
LIGHT = LIGHT / np.linalg.norm(LIGHT)

# Colour regions; the keychain maps them to colours (pet.cpp).
FUR, CREAM, PINK, NOSE, MARK = 1, 2, 3, 4, 5
# Preview colours only.
PREVIEW = {0: (0, 0, 0), FUR: (232, 152, 82), CREAM: (255, 241, 222), PINK: (246, 160, 158), NOSE: (52, 36, 44),
           MARK: (74, 64, 68)}


class Layer:
    def __init__(self, width, height):
        self.w, self.h = width, height
        ys, xs = np.mgrid[0:height * SS, 0:width * SS].astype(np.float32)
        self.x = (xs + 0.5) / SS
        self.y = (ys + 0.5) / SS
        shape = (height * SS, width * SS)
        self.tone = np.zeros(shape, np.float32)
        self.alpha = np.zeros(shape, np.float32)
        self.top = np.zeros(shape, np.uint8)
        self.under = np.zeros(shape, np.uint8)
        self.mix = np.ones(shape, np.float32)
        self.rng = np.random.default_rng(7)

    def paint(self, sdf, region, dome=18.0, softness=0.0, opacity=1.0, rim=0.25):
        """Paint a shape given by its signed distance with dome shading."""
        coverage = np.clip(0.5 - sdf * SS / max(1.0, softness * SS + 1.0), 0, 1) if softness else \
            np.clip(0.5 - sdf * SS, 0, 1)
        depth = np.clip(-sdf / dome, 0, 1)
        height = np.sqrt(1 - (1 - depth) ** 2) * dome
        gy, gx = np.gradient(height, 1.0 / SS)
        normal = np.stack([-gx, -gy, np.ones_like(gx)], -1)
        normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
        lambert = np.clip(normal @ LIGHT, 0, 1)
        t = np.clip((lambert - 0.35) / 0.65, 0, 1)
        # Tone: 0 shade, 1 the region colour, up to 1.6 its highlight.
        tone = np.clip(t * 1.6, 0, 1) + np.clip(t * 1.6 - 1, 0, 1)
        edge = np.clip(1 - (-sdf) / 6, 0, 1) * rim
        tone = tone * (1 - edge)
        a = coverage * opacity
        hit = a > 0.001
        empty = self.alpha < 0.02
        same = self.top == region
        # Remember which region shows through a soft edge.
        new_under = np.where(self.mix >= 0.5, self.top, self.under)
        self.under = np.where(hit & ~same, np.where(empty, region, new_under), self.under)
        self.mix = np.where(hit & same, self.mix + a * (1 - self.mix),
                            np.where(hit, np.where(empty, 1.0, a), self.mix))
        self.top = np.where(hit, region, self.top).astype(np.uint8)
        self.tone = self.tone * (1 - a) + tone * a
        self.alpha = self.alpha + a * (1 - self.alpha)

    def fur(self, strength=5.0):
        """Fine vertical fur grain, kept subtle so it does not shimmer."""
        height, width = self.h * SS, self.w * SS
        noise = self.rng.normal(0, 1, (height // 4 + 1, width)).astype(np.float32)
        streak = np.repeat(noise, 4, axis=0)[:height]
        for axis in (0, 1, 0):
            streak = (np.roll(streak, 1, axis) + streak + np.roll(streak, -1, axis)) / 3
        self.tone = self.tone + streak * strength / 90

    def planes(self):
        size = (round(self.w * SCALE), round(self.h * SCALE))
        smooth = lambda a: np.array(Image.fromarray(a.astype(np.float32)).resize(size, Image.LANCZOS))
        nearest = lambda a: np.array(Image.fromarray(a).resize(size, Image.NEAREST))
        alpha = np.clip(smooth(self.alpha), 0, 1)
        tone = np.clip(smooth(self.tone), 0, 2)
        mix = np.clip(smooth(self.mix), 0, 1)
        top, under = nearest(self.top), nearest(self.under)
        under = np.where(under == 0, top, under)
        to8 = lambda a, k: np.clip(a * k + 0.5, 0, 255).astype(np.uint8)
        return to8(alpha, 255), to8(tone, 127.5), (under | top << 4).astype(np.uint8), to8(mix, 255)


def ellipse(layer, cx, cy, rx, ry):
    dx, dy = (layer.x - cx) / rx, (layer.y - cy) / ry
    return (np.sqrt(dx * dx + dy * dy) - 1) * min(rx, ry)


def tilted(layer, cx, cy, rx, ry, degrees):
    a = np.radians(degrees)
    x, y = layer.x - cx, layer.y - cy
    u, v = x * np.cos(a) + y * np.sin(a), -x * np.sin(a) + y * np.cos(a)
    return (np.sqrt((u / rx) ** 2 + (v / ry) ** 2) - 1) * min(rx, ry)


def smin(a, b, k):
    h = np.clip(0.5 + 0.5 * (b - a) / k, 0, 1)
    return b * (1 - h) + a * h - k * h * (1 - h)


def polygon(layer, points):
    """Signed distance to a polygon (Inigo Quilez)."""
    x, y = layer.x, layer.y
    d = (x - points[0][0]) ** 2 + (y - points[0][1]) ** 2
    s = np.ones_like(x)
    count = len(points)
    for i in range(count):
        j = (i - 1) % count
        ex, ey = points[j][0] - points[i][0], points[j][1] - points[i][1]
        wx, wy = x - points[i][0], y - points[i][1]
        t = np.clip((wx * ex + wy * ey) / (ex * ex + ey * ey), 0, 1)
        bx, by = wx - ex * t, wy - ey * t
        d = np.minimum(d, bx * bx + by * by)
        c1 = y >= points[i][1]
        c2 = y < points[j][1]
        c3 = ex * wy > ey * wx
        flip = (c1 & c2 & c3) | (~c1 & ~c2 & ~c3)
        s = np.where(flip, -s, s)
    return s * np.sqrt(d)


def tube(layer, p0, p1, p2, r0, r1, steps=40):
    """A tapering tube along a quadratic curve; returns the shape and the
    distance along it (0 at p0, 1 at p2) of the nearest point."""
    shape = np.full_like(layer.x, 1e3)
    along = np.zeros_like(layer.x)
    for i in range(steps):
        t = i / (steps - 1)
        px = (1 - t) ** 2 * p0[0] + 2 * (1 - t) * t * p1[0] + t * t * p2[0]
        py = (1 - t) ** 2 * p0[1] + 2 * (1 - t) * t * p1[1] + t * t * p2[1]
        r = r0 + (r1 - r0) * t
        d = ellipse(layer, px, py, r, r)
        along = np.where(d < shape, t, along)
        shape = smin(shape, d, 4)
    return shape, along


def nose(layer, cx, kind="dog"):
    if kind in ("cat", "bunny"):
        shape = polygon(layer, [(cx - 11, 113), (cx + 11, 113), (cx, 123)]) - 3
        layer.paint(shape, PINK, dome=6, rim=0.1)
        return
    shape = polygon(layer, [(cx - 17, 112), (cx + 17, 112), (cx, 128)]) - 5
    layer.paint(shape, NOSE, dome=8, rim=0.1)
    layer.paint(ellipse(layer, cx - 6, 112, 6, 3), NOSE, dome=3, softness=1.2, opacity=0.5, rim=0)


def whiskers(layer, cx):
    for side in (-1, 1):
        for dy, tilt in ((-4, -6), (4, 0), (12, 6)):
            x0, y0 = cx + side * 30, 128 + dy
            x1, y1 = cx + side * 74, 124 + dy + tilt
            ex, ey = x1 - x0, y1 - y0
            t = np.clip(((layer.x - x0) * ex + (layer.y - y0) * ey) / (ex * ex + ey * ey), 0, 1)
            d = np.hypot(layer.x - x0 - ex * t, layer.y - y0 - ey * t) - 0.9
            layer.paint(d, NOSE, dome=1, softness=0.6, opacity=0.55, rim=0)


# ------------------------------------------------------------------ heads
# Every head is 214 x 184 painted units with its middle at x = 107; the eyes
# sit at (107 +- 40, 86) and the mouth under the nose at y ~ 129.

def head(species):
    layer = Layer(214, 184)
    cx = 107
    if species == "dog":
        shape = smin(ellipse(layer, cx, 92, 96, 80),
                     np.minimum(ellipse(layer, cx - 62, 124, 42, 40), ellipse(layer, cx + 62, 124, 42, 40)), 18)
        layer.paint(shape, FUR, dome=46)
        muzzle = smin(ellipse(layer, cx, 132, 56, 40), ellipse(layer, cx, 92, 13, 26), 18)
        muzzle = smin(muzzle, np.minimum(ellipse(layer, cx - 40, 140, 34, 26), ellipse(layer, cx + 40, 140, 34, 26)), 12)
        layer.paint(muzzle + 0.8, CREAM, dome=30, softness=1.6, rim=0.05)
        nose(layer, cx)
    elif species == "cat":
        shape = smin(ellipse(layer, cx, 96, 96, 76),
                     np.minimum(ellipse(layer, cx - 66, 126, 40, 34), ellipse(layer, cx + 66, 126, 40, 34)), 16)
        layer.paint(shape, FUR, dome=44)
        muzzle = np.minimum(ellipse(layer, cx - 17, 130, 22, 17), ellipse(layer, cx + 17, 130, 22, 17))
        muzzle = smin(muzzle, ellipse(layer, cx, 140, 22, 16), 8)
        layer.paint(muzzle + 0.6, CREAM, dome=16, softness=1.4, rim=0.05)
        nose(layer, cx, "cat")
        whiskers(layer, cx)
    elif species == "fox":
        skull = ellipse(layer, cx, 88, 92, 72)
        cheeks = np.minimum(tilted(layer, cx - 66, 128, 46, 24, 22), tilted(layer, cx + 66, 128, 46, 24, -22))
        layer.paint(smin(skull, cheeks, 16), FUR, dome=42)
        white = np.minimum(tilted(layer, cx - 52, 134, 42, 20, 18), tilted(layer, cx + 52, 134, 42, 20, -18))
        white = smin(white, ellipse(layer, cx, 138, 30, 24), 12)
        layer.paint(white + 0.6, CREAM, dome=20, softness=1.8, rim=0.05)
        nose(layer, cx)
    elif species == "bunny":
        shape = smin(ellipse(layer, cx, 96, 88, 80),
                     np.minimum(ellipse(layer, cx - 56, 132, 40, 34), ellipse(layer, cx + 56, 132, 40, 34)), 16)
        layer.paint(shape, FUR, dome=46)
        muzzle = np.minimum(ellipse(layer, cx - 14, 130, 20, 16), ellipse(layer, cx + 14, 130, 20, 16))
        layer.paint(muzzle + 0.6, CREAM, dome=14, softness=1.4, rim=0.05)
        nose(layer, cx, "bunny")
        whiskers(layer, cx)
    else:  # panda
        shape = smin(ellipse(layer, cx, 94, 96, 80),
                     np.minimum(ellipse(layer, cx - 60, 128, 42, 38), ellipse(layer, cx + 60, 128, 42, 38)), 18)
        layer.paint(shape, FUR, dome=46)
        for side in (-1, 1):
            layer.paint(tilted(layer, cx + side * 41, 90, 26, 33, side * -28), MARK, dome=14, softness=1.4, rim=0.1)
        layer.paint(ellipse(layer, cx, 130, 30, 22) + 0.6, CREAM, dome=14, softness=1.4, rim=0.05)
        nose(layer, cx)
    layer.fur(5)
    return layer


# ------------------------------------------------------------------ bodies
# 196 x 150 painted units, the paws on the ground at the bottom.

def ground_shadow(layer, cx):
    shadow = ellipse(layer, cx, 136, 92, 11)
    shade = np.clip(-shadow / 10, 0, 1) * 0.35
    layer.alpha = np.maximum(layer.alpha, shade)
    layer.top = np.where(shade > 0.01, NOSE, layer.top).astype(np.uint8)
    layer.under = layer.top.copy()
    layer.tone = np.where(shade > 0.01, 0.0, layer.tone)


def paws(layer, cx, region, spread=36, y=124, w=28, h=18, toes=True):
    for side in (-1, 1):
        layer.paint(ellipse(layer, cx + side * spread, y, w, h), region, dome=12, rim=0.2)
        if toes:
            for toe in (-9, 0, 9):
                line = np.abs(layer.x - (cx + side * spread + toe)) - 0.6
                line = np.maximum(line, np.abs(layer.y - (y + 9)) - 5)
                layer.paint(line, NOSE, dome=1, softness=0.8, opacity=0.25, rim=0)


def body(species):
    layer = Layer(196, 150)
    cx = 98
    ground_shadow(layer, cx)
    if species == "cat":
        torso = smin(ellipse(layer, cx, 82, 70, 62), ellipse(layer, cx, 114, 78, 22), 18)
        layer.paint(torso, FUR, dome=38)
        layer.paint(ellipse(layer, cx, 70, 34, 48) + 0.8, CREAM, dome=26, softness=1.8, rim=0.05)
        paws(layer, cx, CREAM, spread=30, w=24, h=16)
    elif species == "bunny":
        torso = smin(ellipse(layer, cx, 86, 78, 62), ellipse(layer, cx, 116, 84, 22), 20)
        layer.paint(torso, FUR, dome=40)
        layer.paint(ellipse(layer, cx, 80, 40, 44) + 0.8, CREAM, dome=26, softness=1.8, rim=0.05)
        for side in (-1, 1):
            layer.paint(ellipse(layer, cx + side * 44, 128, 34, 14), CREAM, dome=10, rim=0.2)
    elif species == "panda":
        torso = smin(ellipse(layer, cx, 82, 82, 66), ellipse(layer, cx, 114, 88, 26), 20)
        layer.paint(torso, FUR, dome=40)
        layer.paint(np.maximum(ellipse(layer, cx, 50, 92, 22), torso), MARK, dome=16, softness=1.5, rim=0.1)
        for side in (-1, 1):
            layer.paint(tilted(layer, cx + side * 62, 86, 20, 34, side * 18), MARK, dome=14, rim=0.15)
        paws(layer, cx, MARK, spread=38, w=30, h=20, toes=False)
        for side in (-1, 1):
            layer.paint(ellipse(layer, cx + side * 38, 126, 12, 8), PINK, dome=4, opacity=0.8, rim=0)
    else:  # dog and fox
        torso = smin(ellipse(layer, cx, 78, 80, 66), ellipse(layer, cx, 112, 86, 26), 20)
        layer.paint(torso, FUR, dome=40)
        layer.paint(ellipse(layer, cx, 62, 44, 56) + 0.8, CREAM, dome=30, softness=1.8, rim=0.05)
        if species == "fox":
            for side in (-1, 1):
                leg = np.maximum(ellipse(layer, cx + side * 36, 112, 22, 30), torso)
                layer.paint(leg, MARK, dome=12, softness=1.2, rim=0.1)
            paws(layer, cx, MARK, toes=False)
        else:
            paws(layer, cx, CREAM)
    layer.fur(5)
    return layer


def body_long():
    """A dachshund seen from the front: a long, low body on short legs, the
    back paws peeking out at the sides. 270 x 130 painted units."""
    layer = Layer(270, 130)
    cx = 135
    shadow = ellipse(layer, cx, 118, 124, 9)
    shade = np.clip(-shadow / 10, 0, 1) * 0.35
    layer.alpha = np.maximum(layer.alpha, shade)
    layer.top = np.where(shade > 0.01, NOSE, layer.top).astype(np.uint8)
    layer.under = layer.top.copy()
    layer.tone = np.where(shade > 0.01, 0.0, layer.tone)
    torso = smin(ellipse(layer, cx, 70, 116, 40), ellipse(layer, cx, 94, 122, 18), 16)
    layer.paint(torso, FUR, dome=34)
    layer.paint(ellipse(layer, cx, 58, 40, 42) + 0.8, CREAM, dome=26, softness=1.8, rim=0.05)
    paws(layer, cx, CREAM, spread=24, y=106, w=22, h=13)
    for side in (-1, 1):
        layer.paint(ellipse(layer, cx + side * 98, 106, 24, 13), FUR, dome=10, rim=0.2)
    layer.fur(5)
    return layer


# ------------------------------------------------------------------- ears
# The left ear; the keychain mirrors it for the right one. x, y: where the
# ear's top left sits relative to the head (pixels of a grown-up pet), pivot:
# where it turns, front: drawn over the head (floppy ears).

def ear(kind):
    if kind == "dog_pointy":
        layer = Layer(80, 108)
        layer.paint(polygon(layer, [(40, 10), (70, 92), (10, 92)]) - 9, FUR, dome=16)
        layer.paint(polygon(layer, [(40, 30), (58, 88), (22, 88)]) - 6, PINK, dome=10, softness=1.4, rim=0.1)
        place = (-7, -27, 36, 84, 0)
    elif kind == "dog_floppy":
        layer = Layer(84, 128)
        shape = smin(ellipse(layer, 52, 24, 26, 18), tilted(layer, 40, 70, 28, 50, 14), 16)
        layer.paint(shape, FUR, dome=20)
        place = (-26, 4, 50, 16, 1)
    elif kind == "dog_fluffy":
        layer = Layer(76, 92)
        shape = smin(polygon(layer, [(38, 12), (64, 80), (12, 80)]) - 8, ellipse(layer, 38, 70, 26, 14), 8)
        layer.paint(shape, FUR, dome=16)
        layer.paint(polygon(layer, [(38, 32), (52, 78), (24, 78)]) - 5, CREAM, dome=8, softness=2.2, rim=0.05)
        place = (-2, -14, 34, 70, 0)
    elif kind == "cat":
        layer = Layer(84, 100)
        layer.paint(polygon(layer, [(36, 10), (74, 86), (8, 86)]) - 8, FUR, dome=16)
        layer.paint(polygon(layer, [(36, 30), (60, 82), (20, 82)]) - 5, PINK, dome=10, softness=1.4, rim=0.1)
        place = (-4, -20, 36, 78, 0)
    elif kind == "fox":
        layer = Layer(90, 124)
        outer = polygon(layer, [(42, 8), (80, 110), (8, 110)]) - 8
        layer.paint(outer, FUR, dome=18)
        layer.paint(np.maximum(outer, layer.y - 40), MARK, dome=10, softness=2, rim=0.1)
        layer.paint(polygon(layer, [(42, 40), (64, 104), (22, 104)]) - 6, CREAM, dome=10, softness=2, rim=0.05)
        place = (-16, -44, 38, 98, 0)
    elif kind == "bunny":
        layer = Layer(64, 156)
        layer.paint(ellipse(layer, 32, 78, 25, 72), FUR, dome=18)
        layer.paint(ellipse(layer, 32, 86, 12, 56), PINK, dome=10, softness=1.4, rim=0.1)
        place = (14, -120, 30, 136, 0)
    else:  # panda
        layer = Layer(72, 72)
        layer.paint(ellipse(layer, 36, 38, 30, 28), MARK, dome=16)
        place = (-4, -12, 34, 56, 0)
    layer.fur(5)
    return layer, place


# ------------------------------------------------------------------ tails
# x, y relative to the head, like the body (which sits at 8, 135).

def tail(kind):
    if kind == "dog_curl":
        layer = Layer(70, 104)
        shape, along = tube(layer, (16, 94), (18, 30), (52, 18), 15, 11)
        layer.paint(shape, FUR, dome=14)
        layer.paint(np.maximum(shape, (0.72 - along) * 90) + 1, CREAM, dome=10, softness=2, rim=0.05)
        place = (148, 169, 14, 85)
    elif kind == "dog_fluffy":
        layer = Layer(90, 112)
        shape, along = tube(layer, (18, 100), (10, 36), (62, 24), 16, 22)
        layer.paint(shape, FUR, dome=18)
        layer.paint(np.maximum(shape, (0.7 - along) * 90) + 1, CREAM, dome=12, softness=2.4, rim=0.05)
        place = (142, 160, 16, 92)
    elif kind == "dog_short":
        layer = Layer(44, 50)
        layer.paint(tilted(layer, 22, 26, 13, 18, 30), FUR, dome=10)
        place = (156, 224, 8, 40)
    elif kind == "cat":
        layer = Layer(64, 140)
        shape, along = tube(layer, (14, 130), (60, 80), (30, 14), 9, 8)
        layer.paint(shape, FUR, dome=10)
        place = (150, 140, 12, 124)
    elif kind == "fox":
        layer = Layer(104, 124)
        shape, along = tube(layer, (16, 112), (20, 40), (78, 34), 16, 26)
        layer.paint(shape, FUR, dome=20)
        layer.paint(np.maximum(shape, (0.78 - along) * 90) + 1, CREAM, dome=12, softness=2.6, rim=0.05)
        place = (136, 150, 14, 104)
    elif kind == "bunny":
        layer = Layer(50, 50)
        layer.paint(ellipse(layer, 25, 25, 20, 19), CREAM, dome=12)
        place = (160, 222, 8, 30)
    else:  # panda
        layer = Layer(40, 40)
        layer.paint(ellipse(layer, 20, 20, 14, 13), FUR, dome=10)
        place = (164, 232, 6, 24)
    layer.fur(6)
    return layer, place


# ---------------------------------------------------------------- export

SPECIES = ("dog", "cat", "fox", "bunny", "panda")
EARS = ("dog_pointy", "dog_floppy", "dog_fluffy", "cat", "fox", "bunny", "panda")
TAILS = ("dog_curl", "dog_fluffy", "dog_short", "cat", "fox", "bunny", "panda")


def c_array(name, data):
    rows = []
    for i in range(0, len(data), 24):
        rows.append("    " + ",".join(f"0x{byte:02x}" for byte in data[i:i + 24]) + ",")
    return f"static const uint8_t {name}_map[] = {{\n" + "\n".join(rows) + "\n};\n"


def preview_image(planes):
    alpha, tone, ids, mix = planes
    top, under = ids >> 4, ids & 15
    pick = lambda r: np.array([PREVIEW[int(i)] for i in range(6)], np.float32)[r]
    base = pick(under) * (1 - mix[..., None] / 255) + pick(top) * (mix[..., None] / 255)
    t = tone[..., None] / 127.5
    color = np.where(t < 1, base * (0.62 + 0.38 * t), base + (255 - base) * (t - 1) * 0.45)
    return Image.fromarray(np.dstack([np.clip(color, 0, 255).astype(np.uint8), alpha]))


class Writer:
    def __init__(self, preview):
        self.parts = ["/* Generated by firmware/tools/pet/make_pet_art.py. Do not edit. */", '#include "pet_art.h"', ""]
        self.preview = preview
        self.raw = self.packed = 0
        self.blob = bytearray()
        self.meta = {}

    def piece(self, name, layer, place):
        planes = layer.planes()
        h, w = planes[0].shape
        raw = b"".join(p.tobytes() for p in planes)
        packed = lz4.block.compress(raw, mode="high_compression", compression=12, store_size=False)
        self.raw += len(raw)
        self.packed += len(packed)
        self.parts.append(c_array(f"pet_{name}", packed))
        if self.preview:
            self.preview.mkdir(parents=True, exist_ok=True)
            preview_image(planes).save(self.preview / f"{name}.png")
        x, y, px, py, front = (*place, 0)[:5]
        self.meta[name] = [w, h, x, y, px, py, front, len(raw), len(self.blob), len(packed)]
        self.blob += packed
        return f"{{{w}, {h}, {x}, {y}, {px}, {py}, {front}, {len(raw)}, sizeof(pet_{name}_map), pet_{name}_map}}"


def main():
    preview = Path(sys.argv[1]) if len(sys.argv) > 1 else None
    out = Writer(preview)
    heads = [out.piece(f"head_{s}", head(s), (0, 0, 96, 140)) for s in SPECIES]
    bodies = [out.piece(f"body_{s}", body(s), (8, 135, 88, 135)) for s in SPECIES]
    # The long body of a dachshund (genes bit 27), centred under the head like the others.
    bodies.append(out.piece("body_dog_long", body_long(), (-26, 135, 121, 117)))
    ears = [out.piece(f"ear_{k}", *ear(k)) for k in EARS]
    tails = [out.piece(f"tail_{k}", *tail(k)) for k in TAILS]
    table = lambda name, rows: f"const pet_piece_t {name}[] = {{\n    " + ",\n    ".join(rows) + "\n};\n"
    out.parts += [table("pet_heads", heads), table("pet_bodies", bodies), table("pet_ears", ears),
                  table("pet_tails", tails)]
    OUT.write_text("\n".join(out.parts))
    # pet-art.json: name -> [w, h, x, y, pivot_x, pivot_y, front, raw size, offset, packed size] in pet-art.bin.
    (WEB / "pet-art.bin").write_bytes(bytes(out.blob))
    (WEB / "pet-art.json").write_text(json.dumps(out.meta, separators=(",", ":")) + "\n")
    OUT.with_suffix(".h").write_text(f"""/* Generated by firmware/tools/pet/make_pet_art.py. Do not edit. */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {{
#endif

/* One piece of a pet at its grown-up size, LZ4-compressed as four planes of
   w * h bytes: coverage, tone (127 = the region colour, lower is shade, higher
   highlight), regions (low nibble: the region under a soft edge, high nibble:
   the one on top) and how much the top region covers. */
typedef struct {{
    uint16_t w, h;
    int16_t x, y;              /* top left relative to the head, pixels */
    int16_t pivot_x, pivot_y;  /* where it turns */
    uint8_t front;             /* drawn over the head */
    uint32_t raw_size;
    uint32_t packed_size;
    const uint8_t *packed;
}} pet_piece_t;

enum {{ PET_REGION_NONE, PET_REGION_FUR, PET_REGION_CREAM, PET_REGION_PINK, PET_REGION_NOSE, PET_REGION_MARK }};

/* Grown-up size relative to the painted coordinates. */
#define PET_ADULT_SCALE_MILLI {round(SCALE * 1000)}
/* In the order of genes::Species, genes::Ears and genes::Tail. */
extern const pet_piece_t pet_heads[{len(SPECIES)}];
/* pet_bodies[PET_LONG_BODY]: the dachshund's long body. */
#define PET_LONG_BODY {len(SPECIES)}
extern const pet_piece_t pet_bodies[{len(SPECIES) + 1}];
extern const pet_piece_t pet_ears[{len(EARS)}];
extern const pet_piece_t pet_tails[{len(TAILS)}];

#ifdef __cplusplus
}}
#endif
""")
    print(f"Wrote {OUT}: {out.raw // 1024} KB of pixels in {out.packed // 1024} KB")


if __name__ == "__main__":
    main()
