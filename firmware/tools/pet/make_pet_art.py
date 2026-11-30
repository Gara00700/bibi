#!/usr/bin/env python3
"""Paint the fur layers of the BIBI puppy in all its forms and write them for LVGL.

    python3 firmware/tools/pet/make_pet_art.py [preview-folder]

Writes components/user_app/pet_art.c with one set of layers (head, ears, body,
tail) for every form of tama::Form: baby, child, two teens and five adults,
each with its own size, colours and markings. Every layer is shaded as a soft
dome (light from the upper left) so the puppy reads as round and furry on the
AMOLED. The face (eyes, brows, mouth, tongue, blush) is not painted here: the
firmware draws it live so it can change with every emotion.

The layers are stored LZ4-compressed (about a quarter of their size) and the
firmware unpacks the current form into RAM when the puppy grows.

Needs numpy, Pillow and lz4.
"""

import sys
from dataclasses import dataclass, field
from pathlib import Path

import lz4.block
import numpy as np
from PIL import Image, ImageFilter

OUT = Path(__file__).resolve().parents[2] / "components" / "user_app" / "pet_art.c"
SS = 3  # supersampling for anti-aliased edges
SCALE = 0.9  # final size relative to the coordinates used below
LIGHT = np.array([-0.45, -0.7, 0.95])
LIGHT = LIGHT / np.linalg.norm(LIGHT)

NOSE = np.array([52, 36, 44])
NOSE_LIGHT = np.array([120, 96, 110])
RNG = np.random.default_rng(7)


@dataclass
class Look:
    """Colours, size and markings of one form."""
    scale: float
    fur: tuple = (232, 152, 82)
    fur_shade: tuple = (168, 92, 52)
    fur_light: tuple = (255, 205, 150)
    cream: tuple = (255, 241, 222)
    cream_shade: tuple = (224, 196, 170)
    pink: tuple = (246, 160, 158)
    pink_shade: tuple = (206, 112, 120)
    grain: float = 4           # fur grain strength
    spots: tuple = ()          # marking colour (base, shade, light): eye patch, body spots, ears
    tufts: bool = False        # messy fur on top of the head
    ear_marking: bool = False  # ears in the marking colour
    heart: tuple = ()          # heart on the chest (base, shade, light); also used for marked ears


# Order and meaning follow tama::Form in components/user_app/tama.h.
FORMS = {
    "baby": Look(0.58, fur=(246, 192, 140), fur_shade=(200, 138, 96), fur_light=(255, 226, 190)),
    "child": Look(0.70, fur=(240, 170, 104), fur_shade=(184, 112, 66), fur_light=(255, 214, 166)),
    "teen_good": Look(0.80),
    "teen_rough": Look(0.80, fur=(176, 138, 112), fur_shade=(120, 88, 70), fur_light=(214, 182, 156), grain=9,
                       tufts=True),
    "adult_golden": Look(0.90, fur=(244, 192, 92), fur_shade=(196, 132, 50), fur_light=(255, 232, 160),
                         cream=(255, 246, 228)),
    "adult_spotty": Look(0.90, fur=(250, 244, 236), fur_shade=(206, 192, 180), fur_light=(255, 255, 255),
                         cream=(255, 250, 244), cream_shade=(222, 208, 196),
                         spots=((120, 76, 50), (80, 48, 32), (160, 110, 80)), ear_marking=True),
    "adult_ginger": Look(0.90),
    "adult_choco": Look(0.90, fur=(124, 78, 52), fur_shade=(78, 46, 30), fur_light=(172, 120, 86),
                        cream=(246, 226, 204), cream_shade=(200, 170, 146), pink=(222, 140, 140)),
    "adult_shaggy": Look(0.90, fur=(152, 152, 160), fur_shade=(100, 100, 110), fur_light=(200, 200, 210),
                         cream=(226, 222, 220), cream_shade=(176, 170, 168), grain=11, tufts=True),
    # Only a shared puppy raised almost perfectly: strawberry cream with rose ears.
    "adult_cupid": Look(0.90, fur=(252, 214, 206), fur_shade=(222, 160, 160), fur_light=(255, 238, 232),
                        cream=(255, 248, 244), cream_shade=(232, 206, 200), pink=(250, 150, 170),
                        heart=((236, 104, 132), (190, 64, 96), (255, 160, 178)), ear_marking=True),
}


class Palette:
    """The colours the layer painters use; set from a Look before painting."""

    def use(self, look):
        self.look = look
        for name in ("fur", "fur_shade", "fur_light", "cream", "cream_shade", "pink", "pink_shade"):
            setattr(self, name, np.array(getattr(look, name), np.float32))


P = Palette()
P.use(FORMS["adult_ginger"])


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
    if P.look.tufts:
        for tip in ((cx - 22, 3), (cx, -2), (cx + 20, 4)):
            tuft = polygon(layer, [(tip[0] - 13, 26), (tip[0], tip[1]), (tip[0] + 11, 26)]) - 2
            shape = smin(shape, tuft, 6)
    layer.paint(shape, P.fur, P.fur_shade, P.fur_light, dome=46)
    if P.look.spots:
        base, shade, light = (np.array(c, np.float32) for c in P.look.spots)
        layer.paint(ellipse(layer, cx + 42, 82, 32, 28), base, shade, light, dome=20, softness=1.5, rim=0.1)
    # Cream muzzle, blaze and cheek fur.
    muzzle = smin(ellipse(layer, cx, 132, 56, 40), ellipse(layer, cx, 92, 13, 26), 18)
    muzzle = smin(muzzle, np.minimum(ellipse(layer, cx - 40, 140, 34, 26),
                                     ellipse(layer, cx + 40, 140, 34, 26)), 12)
    layer.paint(muzzle + 0.8, P.cream, P.cream_shade, P.cream + 4, dome=30, softness=1.6, rim=0.05)
    # Nose: rounded triangle with a soft highlight.
    nose = polygon(layer, [(cx - 17, 112), (cx + 17, 112), (cx, 128)]) - 5
    layer.paint(nose, NOSE, NOSE * 0.7, NOSE_LIGHT, dome=8, rim=0.1)
    layer.paint(ellipse(layer, cx - 6, 112, 6, 3), np.array([200, 186, 196]), NOSE_LIGHT, np.array([235, 225, 232]),
                dome=3, softness=1.2, opacity=0.8, rim=0)
    layer.fur(P.look.grain)
    return layer


def ear(inner=True):
    layer = Layer(80, 108)
    outer = polygon(layer, [(40, 10), (70, 92), (10, 92)]) - 9
    if P.look.ear_marking:
        base, shade, light = (np.array(c, np.float32) for c in (P.look.heart or P.look.spots))
        layer.paint(outer, base, shade, light, dome=16)
    else:
        layer.paint(outer, P.fur, P.fur_shade, P.fur_light, dome=16)
    if inner:
        pink = polygon(layer, [(40, 30), (58, 88), (22, 88)]) - 6
        layer.paint(pink, P.pink, P.pink_shade, P.pink + 8, dome=10, softness=1.4, rim=0.1)
    layer.fur(P.look.grain)
    return layer


def body():
    layer = Layer(196, 150)
    cx = 98
    shadow = ellipse(layer, cx, 136, 92, 11)
    shade = np.clip(-shadow / 10, 0, 1) * 0.35
    layer.color = layer.color * (1 - shade[..., None])
    layer.alpha = np.maximum(layer.alpha, shade)
    torso = smin(ellipse(layer, cx, 78, 80, 66), ellipse(layer, cx, 112, 86, 26), 20)
    layer.paint(torso, P.fur, P.fur_shade, P.fur_light, dome=40)
    if P.look.spots:
        base, shade, light = (np.array(c, np.float32) for c in P.look.spots)
        for spot in ((cx - 56, 66, 17, 15), (cx + 58, 92, 14, 12), (cx - 46, 100, 10, 8)):
            layer.paint(np.maximum(ellipse(layer, *spot), torso), base, shade, light, dome=12, softness=1.5,
                        rim=0.05)
    chest = ellipse(layer, cx, 62, 44, 56)
    layer.paint(chest + 0.8, P.cream, P.cream_shade, P.cream + 4, dome=30, softness=1.8, rim=0.05)
    if P.look.heart:
        base, shade, light = (np.array(c, np.float32) for c in P.look.heart)
        lobes = np.minimum(ellipse(layer, cx - 10, 60, 12, 12), ellipse(layer, cx + 10, 60, 12, 12))
        point = polygon(layer, [(cx - 21, 64), (cx + 21, 64), (cx, 88)]) - 1.5
        layer.paint(smin(lobes, point, 4), base, shade, light, dome=10, softness=1.2, rim=0.1)
    for side in (-1, 1):
        paw = ellipse(layer, cx + side * 36, 124, 28, 18)
        layer.paint(paw, P.cream, P.cream_shade, P.cream + 4, dome=12, rim=0.2)
        for toe in (-9, 0, 9):
            line = np.abs(layer.x - (cx + side * 36 + toe)) - 0.6
            line = np.maximum(line, np.abs(layer.y - 133) - 5)
            layer.paint(line, P.cream_shade * 0.9, P.cream_shade * 0.8, P.cream_shade, dome=1, softness=0.8,
                        opacity=0.55, rim=0)
    layer.fur(P.look.grain)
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
    layer.paint(shape, P.fur, P.fur_shade, P.fur_light, dome=14)
    layer.paint(tip + 1, P.cream, P.cream_shade, P.cream + 4, dome=10, softness=2, rim=0.05)
    layer.fur(P.look.grain)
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


def packed_array(name, data):
    return c_array(name, lz4.block.compress(data, mode="high_compression", compression=12, store_size=False))


LAYERS = ("head", "ear_left", "ear_right", "body", "tail")


def main():
    global SCALE, RNG
    preview = Path(sys.argv[1]) if len(sys.argv) > 1 else None
    parts = ["/* Generated by firmware/tools/pet/make_pet_art.py. Do not edit. */",
             '#include "pet_art.h"', ""]
    table = []
    raw_total = packed_total = 0
    for form, look in FORMS.items():
        P.use(look)
        SCALE = look.scale
        RNG = np.random.default_rng(7)
        left_ear = ear()
        layers = {"head": (head(), False), "ear_left": (left_ear, False), "ear_right": (left_ear, True),
                  "body": (body(), False), "tail": (tail(), False)}
        entries = []
        for layer_name, (layer, mirror) in layers.items():
            rgb, alpha = layer.image(mirror)
            height, width = alpha.shape
            if preview:
                preview.mkdir(parents=True, exist_ok=True)
                Image.fromarray(np.dstack([rgb, alpha])).save(preview / f"{form}_{layer_name}.png")
            name = f"pet_{form}_{layer_name}"
            raw = rgb565a8(rgb, alpha)
            array = packed_array(name, raw)
            packed = array.count("0x")
            raw_total += len(raw)
            packed_total += packed
            parts.append(array)
            entries.append(f"{{{width}, {height}, {len(raw)}, sizeof({name}_map), {name}_map}}")
        table.append(f"    /* {form} */ {{{round(look.scale * 1000)}, {{\n        "
                     + ",\n        ".join(entries) + "}},")
    parts.append("const pet_art_form_t pet_art_forms[PET_ART_FORM_COUNT] = {\n" + "\n".join(table) + "\n};\n")
    OUT.write_text("\n".join(parts))
    OUT.with_suffix(".h").write_text(f"""/* Generated by firmware/tools/pet/make_pet_art.py. Do not edit. */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {{
#endif

/* One LZ4-compressed RGB565A8 layer. */
typedef struct {{
    uint16_t w, h;
    uint32_t raw_size;
    uint32_t packed_size;
    const uint8_t *packed;
}} pet_art_layer_t;

enum {{ PET_LAYER_HEAD, PET_LAYER_EAR_LEFT, PET_LAYER_EAR_RIGHT, PET_LAYER_BODY, PET_LAYER_TAIL, PET_LAYER_COUNT }};

typedef struct {{
    uint16_t scale_milli;  /* size relative to the painted coordinates, 1000 = 1.0 */
    pet_art_layer_t layers[PET_LAYER_COUNT];
}} pet_art_form_t;

/* In the order of tama::Form. */
#define PET_ART_FORM_COUNT {len(FORMS)}
extern const pet_art_form_t pet_art_forms[PET_ART_FORM_COUNT];

#ifdef __cplusplus
}}
#endif
""")
    print(f"Wrote {OUT}: {len(FORMS)} forms, {raw_total // 1024} KB of pixels in {packed_total // 1024} KB")


if __name__ == "__main__":
    main()
