"""Tiny software renderer for case previews (no OpenGL needed)."""
from __future__ import annotations

import math

import numpy as np
from PIL import Image, ImageDraw

BG = (250, 240, 230)
PURPLE = (110, 50, 160)
LILAC = (190, 140, 235)
CORAL = (240, 80, 90)
BOARD = (40, 90, 160)
BATTERY = (170, 170, 175)


def rot(yaw, pitch, roll=0.0):
    y, p, r = map(math.radians, (yaw, pitch, roll))
    rz = np.array([[math.cos(r), -math.sin(r), 0], [math.sin(r), math.cos(r), 0], [0, 0, 1]])
    ry = np.array([[math.cos(y), 0, math.sin(y)], [0, 1, 0], [-math.sin(y), 0, math.cos(y)]])
    rx = np.array([[1, 0, 0], [0, math.cos(p), -math.sin(p)], [0, math.sin(p), math.cos(p)]])
    return rx @ ry @ rz


def render(items, R, size=900, ss=2, title=None):
    """items: [(verts Nx3, faces Mx3, rgb, per_face_rgb or None)]. Camera looks down -Z
    of the model frame (model z grows into the case, so we flip it to face the viewer)."""
    W = size * ss
    flip = np.diag([1, 1, -1])
    allv = np.vstack([v for v, *_ in items]) @ (R @ flip).T
    lo, hi = allv.min(0), allv.max(0)
    scale = 0.86 * W / max(hi[0] - lo[0], hi[1] - lo[1])
    ctr = (lo + hi) / 2
    zbuf = np.full((W, W), -np.inf)
    img = np.zeros((W, W, 3))
    img[:] = np.array(BG) / 255
    light = np.array([-0.4, 0.6, 0.7]); light /= np.linalg.norm(light)
    half = np.array([0, 0, 1.0]) + light; half /= np.linalg.norm(half)
    for verts, faces, rgb, face_rgb in items:
        v = (verts @ (R @ flip).T - ctr) * scale
        v[:, 0] += W / 2
        v[:, 1] = W / 2 - v[:, 1]
        tri = v[faces]
        n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
        n[:, 1] *= -1  # screen y is flipped
        ln = np.linalg.norm(n, axis=1)
        ok = ln > 1e-9
        n[ok] /= ln[ok, None]
        diff = np.clip(n @ light, 0, 1)
        spec = np.clip(n @ half, 0, 1) ** 40
        base = np.array(rgb) / 255
        cols = (face_rgb / 255 if face_rgb is not None else np.tile(base, (len(faces), 1)))
        shade = cols * (0.38 + 0.62 * diff[:, None]) + 0.25 * spec[:, None]
        for t, s, front in zip(tri, shade, n[:, 2]):
            x0, y0 = np.floor(t[:, :2].min(0)).astype(int)
            x1, y1 = np.ceil(t[:, :2].max(0)).astype(int)
            x0, y0 = max(x0, 0), max(y0, 0)
            x1, y1 = min(x1, W - 1), min(y1, W - 1)
            if x1 < x0 or y1 < y0:
                continue
            xs, ys = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
            (ax, ay, az), (bx, by, bz), (cx, cy, cz) = t
            d = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
            if abs(d) < 1e-12:
                continue
            w0 = ((by - cy) * (xs - cx) + (cx - bx) * (ys - cy)) / d
            w1 = ((cy - ay) * (xs - cx) + (ax - cx) * (ys - cy)) / d
            w2 = 1 - w0 - w1
            m = (w0 >= -1e-6) & (w1 >= -1e-6) & (w2 >= -1e-6)
            if not m.any():
                continue
            z = w0 * az + w1 * bz + w2 * cz
            sub = zbuf[y0:y1 + 1, x0:x1 + 1]
            m &= z > sub
            sub[m] = z[m]
            img[y0:y1 + 1, x0:x1 + 1][m] = np.clip(s, 0, 1)
    im = Image.fromarray((img * 255).astype(np.uint8)).resize((size, size), Image.LANCZOS)
    if title:
        ImageDraw.Draw(im).text((16, 12), title, fill=(60, 40, 80))
    return im


def _item(tm, rgb, face_rgb=None, offset=(0, 0, 0)):
    return (np.asarray(tm.vertices) + np.array(offset), np.asarray(tm.faces), rgb, face_rgb)


def inlay_colors(tm):
    c = tm.triangles_center
    return np.where(c[:, [0]] < 0, np.array(CORAL), np.array(LILAC)).astype(float)


def render_all(asm, out):
    shell, cover, plunger, inlay = asm["shell"], asm["cover"], asm["plunger"], asm["inlay"]
    base = [_item(shell, PURPLE), _item(cover, LILAC), _item(plunger, LILAC)]
    if inlay is not None:
        base.append(_item(inlay, CORAL, inlay_colors(inlay), offset=(0, 0, -0.01)))

    render(base, rot(-25, 15), title="BIBI - front 3/4").save(out / "preview_front.png")
    render(base, rot(155, 15), title="BIBI - back 3/4").save(out / "preview_back.png")

    ex = [_item(shell, PURPLE), _item(cover, LILAC, offset=(0, 0, 22)),
          _item(asm["board"], BOARD, offset=(0, 0, 0)), _item(asm["battery"], BATTERY, offset=(0, 0, 0))]
    if inlay is not None:
        ex.append(_item(inlay, CORAL, inlay_colors(inlay), offset=(0, 0, -0.01)))
    render(ex, rot(140, 25), title="exploded: cover lifted, board + battery inside").save(out / "preview_exploded.png")

    sec = [_item(tm, globals()[c]) for tm, c in asm["sec_x"] if len(tm.faces)]
    render(sec, rot(90, 0), title="section x=0 (front on the right)").save(out / "preview_section.png")
    sec = [_item(tm, globals()[c]) for tm, c in asm["sec_z"] if len(tm.faces)]
    render(sec, rot(180, 0), title="section at button height, seen from the back").save(out / "preview_buttons.png")
