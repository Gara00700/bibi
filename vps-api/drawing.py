"""Drawings made with a finger on a keychain, turned into a photo for the partner.

The keychain sends its strokes, not pixels: b"BD\\x01", then for every stroke a
colour index (u8), a point count (u16 LE) and the points (x, y as u16 LE) on the
466 x 466 screen. Here they are drawn as round 8-pixel lines on black, the
way the keychain showed them, into the RGB565 photo format of the album.
"""

import struct

SIDE = 466
RADIUS = 4
MOST_POINTS = 3000
MOST_BYTES = 3 + MOST_POINTS * 4 + 3 * MOST_POINTS
# together.cpp: palette[]
PALETTE = (0xFFF4EA, 0xFF8A5B, 0xFF5E87, 0xFFD95A, 0x7DDBA3, 0x8FB8FF)
DISC = [(dx, dy) for dy in range(-RADIUS, RADIUS + 1) for dx in range(-RADIUS, RADIUS + 1)
        if dx * dx + dy * dy <= RADIUS * RADIUS + 1]


def rgb565(color):
    value = ((color >> 16 & 0xF8) << 8) | ((color >> 8 & 0xFC) << 3) | ((color & 0xFF) >> 3)
    return value & 0xFF, value >> 8


def parse(body):
    """The strokes as [(colour index, [(x, y), ...])], or None for anything malformed."""
    if len(body) < 3 or len(body) > MOST_BYTES or body[:3] != b"BD\x01":
        return None
    strokes, at, total = [], 3, 0
    while at < len(body):
        if at + 3 > len(body):
            return None
        color, count = body[at], struct.unpack_from("<H", body, at + 1)[0]
        at += 3
        if color >= len(PALETTE) or not count or at + count * 4 > len(body):
            return None
        points = [struct.unpack_from("<HH", body, at + i * 4) for i in range(count)]
        if any(x >= SIDE or y >= SIDE for x, y in points):
            return None
        total += count
        if total > MOST_POINTS:
            return None
        strokes.append((color, points))
        at += count * 4
    return strokes or None


def render(strokes):
    """466 x 466 RGB565 (little endian) with the strokes on black."""
    pixels = bytearray(SIDE * SIDE * 2)

    def stamp(cx, cy, lo, hi):
        for dx, dy in DISC:
            x, y = cx + dx, cy + dy
            if 0 <= x < SIDE and 0 <= y < SIDE:
                i = (y * SIDE + x) * 2
                pixels[i] = lo
                pixels[i + 1] = hi

    for color, points in strokes:
        lo, hi = rgb565(PALETTE[color])
        previous = points[0]
        stamp(previous[0], previous[1], lo, hi)
        for point in points[1:]:
            (x1, y1), (x2, y2) = previous, point
            steps = max(abs(x2 - x1), abs(y2 - y1)) // 2 + 1
            for step in range(1, steps + 1):
                stamp(round(x1 + (x2 - x1) * step / steps), round(y1 + (y2 - y1) * step / steps), lo, hi)
            previous = point
    return bytes(pixels)
