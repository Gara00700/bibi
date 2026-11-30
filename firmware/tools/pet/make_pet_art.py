#!/usr/bin/env python3
"""Paint the fur layers of the BIBI puppy and write them as LVGL images.

    python3 firmware/tools/pet/make_pet_art.py [preview-folder]

Writes components/user_app/pet_art.c. Every layer is shaded as a soft dome
(light from the upper left) so the puppy reads as round and furry on the
AMOLED. The face (eyes, brows, mouth, tongue, blush) is not painted here: the
firmware draws it live so it can change with every emotion.

Needs numpy and Pillow.
"""

import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

OUT = Path(__file__).resolve().parents[2] / "components" / "user_app" / "pet_art.c"
SS = 3  # supersampling for anti-aliased edges
SCALE = 0.9  # final size relative to the coordinates used below
LIGHT = np.array([-0.45, -0.7, 0.95])
LIGHT = LIGHT / np.linalg.norm(LIGHT)

FUR = np.array([232, 152, 82])
FUR_SHADE = np.array([168, 92, 52])
FUR_LIGHT = np.array([255, 205, 150])
CREAM = np.array([255, 241, 222])
CREAM_SHADE = np.array([224, 196, 170])
PINK = np.array([246, 160, 158])
PINK_SHADE = np.array([206, 112, 120])
NOSE = np.array([52, 36, 44])
NOSE_LIGHT = np.array([120, 96, 110])
RNG = np.random.default_rng(7)


class Layer:
    def __init__(self, width, height):
        self.w, self.h = width, height
        ys, xs = np.mgrid[0:height * SS, 0:width * SS].astype(np.float32)
        self.x = (xs + 0.5) / SS
        self.y = (ys + 0.5) / SS
        self.color = np.zeros((height * SS, width * SS, 3), np.float32)
        self.alpha = np.zeros((height * SS, width * SS), np.float32)

    def paint(self, sdf, base, shade, light, dome=18.0, softness=0.0, opacity=1.0, rim=0.25):
        """Paint a shape given by its signed distance with dome shading."""
        coverage = np.clip(0.5 - sdf * SS / max(1.0, softness * SS + 1.0), 0, 1) if softness else \
            np.clip(0.5 - sdf * SS, 0, 1)
        depth = np.clip(-sdf / dome, 0, 1)
        height = np.sqrt(1 - (1 - depth) ** 2) * dome
        gy, gx = np.gradient(height, 1.0 / SS)
        normal = np.stack([-gx, -gy, np.ones_like(gx)], -1)
        normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
        lambert = np.clip(normal @ LIGHT, 0, 1)
        tone = np.clip((lambert - 0.35) / 0.65, 0, 1)[..., None]
        color = shade + (base - shade) * np.clip(tone * 1.6, 0, 1)
        color = color + (light - base) * np.clip(tone * 1.6 - 1, 0, 1)
        # Darker rim where the fur turns away from the viewer.
        edge = np.clip(1 - (-sdf) / 6, 0, 1)[..., None] * rim
        color = color * (1 - edge) + shade * edge
        a = coverage * opacity
        self.color = self.color * (1 - a[..., None]) + color * a[..., None]
        self.alpha = self.alpha + a * (1 - self.alpha)

    def fur(self, strength=6.0):
        """Fine vertical fur grain, kept subtle so it does not shimmer."""
        height, width = self.h * SS, self.w * SS
        noise = RNG.normal(0, 1, (height // 4 + 1, width)).astype(np.float32)
        streak = np.repeat(noise, 4, axis=0)[:height]
        for axis in (0, 1, 0):
            streak = (np.roll(streak, 1, axis) + streak + np.roll(streak, -1, axis)) / 3
        self.color = self.color + streak[..., None] * strength

    def image(self, mirror=False):
        size = (round(self.w * SCALE), round(self.h * SCALE))
        color = np.dstack([np.array(Image.fromarray(self.color[..., i]).resize(size, Image.LANCZOS))
                           for i in range(3)])
        alpha = np.clip(np.array(Image.fromarray(self.alpha).resize(size, Image.LANCZOS)), 0, 1)
        if mirror:
            color, alpha = color[:, ::-1], alpha[:, ::-1]
        # Transparent pixels keep the nearby fur colour so rotation and
        # bilinear filtering do not pull dark fringes into the edges.
        rgb = np.clip(color, 0, 255)
        grown = Image.fromarray(rgb.astype(np.uint8)).filter(ImageFilter.MaxFilter(3))
        rgb = np.where(alpha[..., None] > 0.02, rgb, np.array(grown, np.float32))
        return rgb.astype(np.uint8), np.clip(alpha * 255 + 0.5, 0, 255).astype(np.uint8)


def ellipse(layer, cx, cy, rx, ry):
    dx, dy = (layer.x - cx) / rx, (layer.y - cy) / ry
    return (np.sqrt(dx * dx + dy * dy) - 1) * min(rx, ry)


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


# ---------------------------------------------------------------- layers

def head():
    layer = Layer(214, 184)
    cx = 107
    skull = ellipse(layer, cx, 92, 96, 80)
    cheeks = np.minimum(ellipse(layer, cx - 62, 124, 42, 40), ellipse(layer, cx + 62, 124, 42, 40))
    shape = smin(skull, cheeks, 18)
    layer.paint(shape, FUR, FUR_SHADE, FUR_LIGHT, dome=46)
    # Cream muzzle, blaze and cheek fur.
    muzzle = smin(ellipse(layer, cx, 132, 56, 40), ellipse(layer, cx, 92, 13, 26), 18)
    muzzle = smin(muzzle, np.minimum(ellipse(layer, cx - 40, 140, 34, 26),
                                     ellipse(layer, cx + 40, 140, 34, 26)), 12)
    layer.paint(muzzle + 0.8, CREAM, CREAM_SHADE, CREAM + 4, dome=30, softness=1.6, rim=0.05)
    # Nose: rounded triangle with a soft highlight.
    nose = polygon(layer, [(cx - 17, 112), (cx + 17, 112), (cx, 128)]) - 5
    layer.paint(nose, NOSE, NOSE * 0.7, NOSE_LIGHT, dome=8, rim=0.1)
    layer.paint(ellipse(layer, cx - 6, 112, 6, 3), np.array([200, 186, 196]), NOSE_LIGHT, np.array([235, 225, 232]),
                dome=3, softness=1.2, opacity=0.8, rim=0)
    layer.fur(4)
    return layer


def ear(inner=True):
    layer = Layer(80, 108)
    outer = polygon(layer, [(40, 10), (70, 92), (10, 92)]) - 9
    layer.paint(outer, FUR, FUR_SHADE, FUR_LIGHT, dome=16)
    if inner:
        pink = polygon(layer, [(40, 30), (58, 88), (22, 88)]) - 6
        layer.paint(pink, PINK, PINK_SHADE, PINK + 8, dome=10, softness=1.4, rim=0.1)
    layer.fur(4)
    return layer


def body():
    layer = Layer(196, 150)
    cx = 98
    shadow = ellipse(layer, cx, 136, 92, 11)
    shade = np.clip(-shadow / 10, 0, 1) * 0.35
    layer.color = layer.color * (1 - shade[..., None])
    layer.alpha = np.maximum(layer.alpha, shade)
    torso = smin(ellipse(layer, cx, 78, 80, 66), ellipse(layer, cx, 112, 86, 26), 20)
    layer.paint(torso, FUR, FUR_SHADE, FUR_LIGHT, dome=40)
    chest = ellipse(layer, cx, 62, 44, 56)
    layer.paint(chest + 0.8, CREAM, CREAM_SHADE, CREAM + 4, dome=30, softness=1.8, rim=0.05)
    for side in (-1, 1):
        paw = ellipse(layer, cx + side * 36, 124, 28, 18)
        layer.paint(paw, CREAM, CREAM_SHADE, CREAM + 4, dome=12, rim=0.2)
        for toe in (-9, 0, 9):
            line = np.abs(layer.x - (cx + side * 36 + toe)) - 0.6
            line = np.maximum(line, np.abs(layer.y - 133) - 5)
            layer.paint(line, CREAM_SHADE * 0.9, CREAM_SHADE * 0.8, CREAM_SHADE, dome=1, softness=0.8,
                        opacity=0.55, rim=0)
    layer.fur(4)
    return layer


def tail():
    layer = Layer(70, 104)
    shape = np.full_like(layer.x, 1e3)
    tip = np.full_like(layer.x, 1e3)
    for i in range(40):
        t = i / 39
        # Quadratic curve from the base (bottom left) curling up and right.
        px = (1 - t) ** 2 * 16 + 2 * (1 - t) * t * 18 + t * t * 52
        py = (1 - t) ** 2 * 94 + 2 * (1 - t) * t * 30 + t * t * 18
        r = 15 - 4 * t
        d = ellipse(layer, px, py, r, r)
        shape = smin(shape, d, 4)
        if t > 0.72:
            tip = smin(tip, d - 0.5, 4)
    layer.paint(shape, FUR, FUR_SHADE, FUR_LIGHT, dome=14)
    layer.paint(tip + 1, CREAM, CREAM_SHADE, CREAM + 4, dome=10, softness=2, rim=0.05)
    layer.fur(4)
    return layer


# ---------------------------------------------------------------- export

def rgb565a8(rgb, alpha):
    r, g, b = (rgb[..., i].astype(np.uint16) for i in range(3))
    pixels = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
    return pixels.astype("<u2").tobytes() + alpha.tobytes()


def c_array(name, data):
    rows = []
    for i in range(0, len(data), 24):
        rows.append("    " + ",".join(f"0x{byte:02x}" for byte in data[i:i + 24]) + ",")
    return f"static const uint8_t {name}_map[] = {{\n" + "\n".join(rows) + "\n};\n"


def main():
    preview = Path(sys.argv[1]) if len(sys.argv) > 1 else None
    left_ear = ear()
    layers = {"pet_head": (head(), False), "pet_ear_left": (left_ear, False), "pet_ear_right": (left_ear, True),
              "pet_body": (body(), False), "pet_tail": (tail(), False)}
    parts = ["/* Generated by firmware/tools/pet/make_pet_art.py. Do not edit. */",
             '#include "pet_art.h"', ""]
    for name, (layer, mirror) in layers.items():
        rgb, alpha = layer.image(mirror)
        height, width = alpha.shape
        if preview:
            preview.mkdir(parents=True, exist_ok=True)
            Image.fromarray(np.dstack([rgb, alpha])).save(preview / f"{name}.png")
        parts.append(c_array(name, rgb565a8(rgb, alpha)))
        parts.append(f"""const lv_image_dsc_t {name} = {{
    .header = {{.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565A8,
               .w = {width}, .h = {height}, .stride = {width * 2}}},
    .data_size = sizeof({name}_map),
    .data = {name}_map,
}};
""")
    OUT.write_text("\n".join(parts))
    OUT.with_suffix(".h").write_text(
        "/* Generated by firmware/tools/pet/make_pet_art.py. Do not edit. */\n#pragma once\n"
        '#include "lvgl.h"\n\n#ifdef __cplusplus\nextern "C" {\n#endif\n\n'
        + "".join(f"extern const lv_image_dsc_t {name};\n" for name in layers)
        + "\n#ifdef __cplusplus\n}\n#endif\n")
    print(f"Wrote {OUT} ({OUT.stat().st_size // 1024} KB source)")


if __name__ == "__main__":
    main()
