#!/usr/bin/env python3
"""Paint the five photo reactions as shaded 128 px icons for LVGL.

    python3 firmware/tools/pet/make_reaction_art.py [preview-folder]

Writes components/user_app/reaction_art.c with the same dome shading as the
puppy (make_pet_art.py), so reactions and pet look like one set.
"""

import sys
from pathlib import Path

import numpy as np
from PIL import Image

import make_pet_art as art

OUT = Path(__file__).resolve().parents[2] / "components" / "user_app" / "reaction_art.c"
SIDE = 128          # painting canvas; coordinates below refer to it
OUTPUT_SIDE = 116   # the size the picker shows at rest, so it draws without scaling
C = SIDE / 2

YELLOW = np.array([255, 204, 77])
YELLOW_SHADE = np.array([226, 142, 40])
YELLOW_LIGHT = np.array([255, 238, 168])
RED = np.array([255, 92, 110])
RED_SHADE = np.array([196, 40, 74])
RED_LIGHT = np.array([255, 170, 182])
ANGRY = np.array([255, 110, 76])
ANGRY_SHADE = np.array([190, 46, 34])
ANGRY_LIGHT = np.array([255, 178, 140])
INK = np.array([70, 36, 30])
MOUTH = np.array([110, 30, 48])
TONGUE = np.array([255, 120, 140])
TEAR = np.array([120, 200, 255])
BLUSH = np.array([255, 120, 120])


def capsule(layer, x1, y1, x2, y2, radius):
    px, py = layer.x - x1, layer.y - y1
    dx, dy = x2 - x1, y2 - y1
    t = np.clip((px * dx + py * dy) / (dx * dx + dy * dy + 1e-9), 0, 1)
    return np.hypot(px - dx * t, py - dy * t) - radius


def arc(layer, cx, cy, radius, start, end, width):
    """Stroke of a circle between angles in degrees (0 = right, clockwise)."""
    d = np.full_like(layer.x, 1e3)
    for t in np.linspace(start, end, 24):
        a = np.radians(t)
        d = np.minimum(d, np.hypot(layer.x - cx - np.cos(a) * radius, layer.y - cy - np.sin(a) * radius))
    return d - width / 2


def flat(layer, sdf, color, opacity=1.0):
    layer.paint(sdf, color, color * 0.8, np.minimum(color + 30, 255), dome=4, rim=0.05, opacity=opacity)


def heart_shape(layer, cx, cy, size):
    """Smooth heart from the implicit curve (x^2 + y^2 - 1)^3 = x^2 y^3."""
    k = size * 0.42
    u = (layer.x - cx) / k
    v = -(layer.y - cy) / k + 0.15
    f = (u * u + v * v - 1) ** 3 - u * u * v ** 3
    gy, gx = np.gradient(f, 1.0 / art.SS)
    edge = np.clip(f / (np.hypot(gx, gy) + 1e-6), -60, 60)
    # f / |grad f| is a good distance only near the outline. Inside, use a
    # blurred mask as the height so the dome shading has no rings.
    height = (edge < 0).astype(np.float32)
    for _ in range(3):
        height = box_blur(height, int(size * 0.12 * art.SS))
    inside = np.clip((height - 0.5) * 2, 0, 1)  # 0 on the outline, 1 deep inside
    return np.where(edge > 0, edge, -inside * size * 0.35)


def box_blur(a, radius):
    for axis in (0, 1):
        padded = np.pad(a, [(radius + 1, radius) if i == axis else (0, 0) for i in range(2)], mode="edge")
        total = np.cumsum(padded, axis=axis)
        a = (np.take(total, range(2 * radius + 1, total.shape[axis]), axis=axis)
             - np.take(total, range(0, total.shape[axis] - 2 * radius - 1), axis=axis)) / (2 * radius + 1)
    return a


def face(layer, base=YELLOW, shade=YELLOW_SHADE, light=YELLOW_LIGHT):
    layer.paint(art.ellipse(layer, C, C + 2, 56, 54), base, shade, light, dome=40, rim=0.3)


def shine(layer, x=C - 22, y=C - 30, w=18, h=10):
    layer.paint(art.ellipse(layer, x, y, w, h), np.array([255, 255, 255]), np.array([255, 250, 230]),
                np.array([255, 255, 255]), dome=4, softness=3, opacity=0.55, rim=0)


def heart():
    layer = art.Layer(SIDE, SIDE)
    layer.paint(heart_shape(layer, C, C + 2, 112), RED, RED_SHADE, RED_LIGHT, dome=30, rim=0.12)
    shine(layer, C - 26, C - 22, 14, 9)
    return layer


def laugh():
    layer = art.Layer(SIDE, SIDE)
    face(layer)
    for side in (-1, 1):
        flat(layer, arc(layer, C + side * 20, C - 6, 11, 200, 340, 6), INK)
        tear = art.smin(art.ellipse(layer, C + side * 52, C + 6, 9, 11),
                        art.polygon(layer, [(C + side * 45, C + 2), (C + side * 59, C + 2), (C + side * 48, C - 14)]), 3)
        layer.paint(tear, TEAR, TEAR * 0.7, np.array([220, 245, 255]), dome=8, rim=0.1)
    mouth = np.maximum(art.ellipse(layer, C, C + 14, 34, 30), C + 12 - layer.y)
    flat(layer, mouth, MOUTH)
    tongue = np.maximum(art.ellipse(layer, C, C + 40, 18, 12), mouth)
    flat(layer, tongue, TONGUE)
    shine(layer)
    return layer


def think():
    layer = art.Layer(SIDE, SIDE)
    face(layer)
    for side in (-1, 1):
        layer.paint(art.ellipse(layer, C + side * 20, C - 6, 8, 11), INK, INK * 0.6, INK + 40, dome=5, rim=0)
        flat(layer, art.ellipse(layer, C + side * 20 + 3, C - 10, 3, 3), np.array([255, 255, 255]))
    flat(layer, arc(layer, C + 22, C - 24, 13, 205, 330, 5), INK)        # raised brow
    flat(layer, capsule(layer, C - 30, C - 24, C - 10, C - 22, 2.5), INK)  # flat brow
    flat(layer, capsule(layer, C - 12, C + 26, C + 14, C + 20, 3), INK)    # sideways mouth
    shine(layer)
    return layer


def angry():
    layer = art.Layer(SIDE, SIDE)
    face(layer, ANGRY, ANGRY_SHADE, ANGRY_LIGHT)
    for side in (-1, 1):
        flat(layer, capsule(layer, C + side * 34, C - 26, C + side * 10, C - 14, 4), INK)
        layer.paint(art.ellipse(layer, C + side * 20, C - 2, 7, 8), INK, INK * 0.6, INK + 40, dome=5, rim=0)
    flat(layer, arc(layer, C, C + 40, 18, 215, 325, 6), INK)
    shine(layer)
    return layer


def kiss():
    layer = art.Layer(SIDE, SIDE)
    face(layer)
    layer.paint(art.ellipse(layer, C - 20, C - 6, 8, 11), INK, INK * 0.6, INK + 40, dome=5, rim=0)
    flat(layer, art.ellipse(layer, C - 17, C - 10, 3, 3), np.array([255, 255, 255]))
    flat(layer, arc(layer, C + 20, C - 2, 10, 200, 340, 5), INK)          # wink
    for side in (-1, 1):
        flat(layer, art.ellipse(layer, C + side * 34, C + 14, 10, 6), BLUSH, opacity=0.45)
    lips = art.smin(art.ellipse(layer, C + 2, C + 20, 7, 5), art.ellipse(layer, C + 2, C + 30, 7, 5), 3)
    layer.paint(lips, np.array([226, 60, 90]), np.array([170, 30, 60]), np.array([255, 140, 160]), dome=5, rim=0.1)
    layer.paint(heart_shape(layer, C + 40, C + 34, 30), RED, RED_SHADE, RED_LIGHT, dome=10, rim=0.2)
    shine(layer)
    return layer


def main():
    art.SCALE = OUTPUT_SIDE / SIDE
    preview = Path(sys.argv[1]) if len(sys.argv) > 1 else None
    layers = {"reaction_heart": heart(), "reaction_laugh": laugh(), "reaction_think": think(),
              "reaction_angry": angry(), "reaction_kiss": kiss()}
    parts = ["/* Generated by firmware/tools/pet/make_reaction_art.py. Do not edit. */",
             '#include "reaction_art.h"', ""]
    for name, layer in layers.items():
        rgb, alpha = layer.image()
        side = alpha.shape[0]
        if preview:
            preview.mkdir(parents=True, exist_ok=True)
            Image.fromarray(np.dstack([rgb, alpha])).save(preview / f"{name}.png")
        parts.append(art.c_array(name, art.rgb565a8(rgb, alpha)))
        parts.append(f"""const lv_image_dsc_t {name} = {{
    .header = {{.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565A8,
               .w = {side}, .h = {side}, .stride = {side * 2}}},
    .data_size = sizeof({name}_map),
    .data = {name}_map,
}};
""")
    OUT.write_text("\n".join(parts))
    OUT.with_suffix(".h").write_text(
        "/* Generated by firmware/tools/pet/make_reaction_art.py. Do not edit. */\n#pragma once\n"
        '#include "lvgl.h"\n\n#ifdef __cplusplus\nextern "C" {\n#endif\n\n'
        + "".join(f"extern const lv_image_dsc_t {name};\n" for name in layers)
        + "\n#ifdef __cplusplus\n}\n#endif\n")
    print(f"Wrote {OUT}")


if __name__ == "__main__":
    main()
