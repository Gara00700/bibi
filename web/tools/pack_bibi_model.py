"""Generate the visual Bibi mesh from the photographed pink prototype.

The measurements are proportions for the viewer, not fabrication dimensions.
Run: python3 web/tools/pack_bibi_model.py web/dist/bibi-model.bin
"""
import math
import struct
import sys
from pathlib import Path

SAMPLES = 160
DISPLAY_RADIUS = 17.4

# Trace the right half seen from the screen, then mirror it.
CONTOUR = (
    ((0, 26), (12, 26), (19, 17), (25, 4)),
    ((25, 4), (30, -7), (29, -17), (20, -23)),
    ((20, -23), (15, -27), (7, -27), (0, -27)),
)


def cubic(points, t):
    a, b, c, d = points
    u = 1 - t
    return tuple(u**3*a[i] + 3*u*u*t*b[i] + 3*u*t*t*c[i] + t**3*d[i]
                 for i in range(2))


def silhouette():
    side = [cubic(segment, sample / 64) for segment in CONTOUR for sample in range(64)]
    points = side + [(0, -27)] + [(-x, y) for x, y in reversed(side[1:])]
    polar = sorted((math.atan2(y, x) % math.tau, math.hypot(x, y)) for x, y in points)
    polar = [(polar[-1][0] - math.tau, polar[-1][1]), *polar,
             (polar[0][0] + math.tau, polar[0][1])]
    radii = []
    for index in range(SAMPLES):
        angle = math.tau * index / SAMPLES
        (a, r), (b, s) = next((p, q) for p, q in zip(polar, polar[1:]) if p[0] <= angle <= q[0])
        radii.append(r + (s - r) * (angle - a) / (b - a))
    return radii


RADII = silhouette()
ANGLES = [math.tau * i / SAMPLES for i in range(SAMPLES)]


def normal(point):
    length = math.hypot(*point)
    return tuple(value / length for value in point)


def outline_radius(angle):
    index = angle / math.tau * SAMPLES
    whole = math.floor(index)
    r = RADII[whole % SAMPLES]
    s = RADII[(whole + 1) % SAMPLES]
    return r + (s - r) * (index - whole)


def vertex(point, direction):
    return struct.pack('<6h', *(round(v * 100) for v in point),
                       *(round(v * 32767) for v in normal(direction)))


def quad(blob, a, b, c, d):
    blob.extend(a + b + c + a + c + d)


def ring(radius, depth, radial_normal, depth_normal):
    return [vertex((radius(i) * math.cos(angle), radius(i) * math.sin(angle), depth),
                   (radial_normal * math.cos(angle), radial_normal * math.sin(angle), depth_normal))
            for i, angle in enumerate(ANGLES)]


def join(blob, first, second):
    for i in range(SAMPLES):
        j = (i + 1) % SAMPLES
        quad(blob, first[i], first[j], second[j], second[i])


def shell():
    front, rear = bytearray(), bytearray()
    profile = (
        # Radius reduction, depth, radial normal, depth normal.
        (None, .45, -.25, -1), (None, 0, -.10, -1),
        (2.1, 0, 0, -1), (.85, .45, .55, -.83), (.15, 1.5, .88, -.48),
        (0, 2.8, 1, 0), (0, 8.0, 1, 0), (.17, 8.4, 1, 0),
        (.17, 8.67, 1, 0), (0, 9.0, 1, 0), (0, 20.7, 1, 0),
        (.22, 22.1, .9, .40), (.95, 23.2, .60, .80), (2.3, 23.7, 0, 1),
    )
    rings = []
    for i, (inset, depth, side, cap) in enumerate(profile):
        def radius(n):
            if inset is None:
                return DISPLAY_RADIUS + (.50 if i == 1 else 0)
            return RADII[n] - inset
        rings.append(ring(radius, depth, side, cap))
    for i, (a, b) in enumerate(zip(rings, rings[1:])):
        join(front if i < 7 else rear, a, b)
    center = vertex((0, 0, 23.7), (0, 0, 1))
    for i, corner in enumerate(rings[-1]):
        rear.extend(center + corner + rings[-1][(i + 1) % SAMPLES])
    return front, rear


def lug(blob):
    # The lanyard hole runs across the case, as seen in the side photograph.
    rings = []
    for x, ry, rz, direction in (
        (-2.9, 2.0, 2.0, (-1, 0, 0)), (-2.9, 6.0, 5.3, (-1, 0, 0)),
        (2.9, 6.0, 5.3, (1, 0, 0)), (2.9, 2.0, 2.0, (1, 0, 0)),
    ):
        rings.append([vertex((x, 27.1 + ry * math.cos(angle), 8.4 + rz * math.sin(angle)),
                             direction) for angle in ANGLES])
    for a, b in zip(rings, rings[1:] + rings[:1]):
        join(blob, a, b)


def detail(blob, center_angle, depth, width, height, proud):
    """Wrap a rounded rectangular face against the curved side of the housing."""
    r = outline_radius(center_angle)
    tangent = (-math.sin(center_angle), math.cos(center_angle), 0)
    radial = (math.cos(center_angle), math.sin(center_angle), 0)
    corner = min(height, width) * .24
    rings = []
    for inset, lift in ((0, proud * .32), (.18, proud)):
        corners = []
        for cx, cz, start in ((1, 1, 0), (-1, 1, 90), (-1, -1, 180), (1, -1, 270)):
            for step in range(5):
                arc = math.radians(start + step * 22.5)
                u = cx*(width/2-corner) + (corner-inset)*math.cos(arc)
                v = cz*(height/2-corner) + (corner-inset)*math.sin(arc)
                angle = center_angle + u/r
                distance = outline_radius(angle) + lift
                point = (distance * math.cos(angle), distance * math.sin(angle), depth + v)
                direction = tuple(radial[i] + (tangent[i]*math.cos(arc) + (math.sin(arc) if i == 2 else 0)) * (.35 if inset == 0 else .08) for i in range(3))
                corners.append(vertex(point, direction))
        rings.append(corners)
    center = vertex(((r+proud)*radial[0], (r+proud)*radial[1], depth), radial)
    for i, outside in enumerate(rings[0]):
        j = (i + 1) % len(rings[0])
        quad(blob, outside, rings[0][j], rings[1][j], rings[1][i])
        blob.extend(center + rings[1][i] + rings[1][j])


def build():
    front, rear = shell()
    lug(front)
    seam, buttons, port = bytearray(), bytearray(), bytearray()
    join(seam, ring(lambda n: RADII[n] - .15, 8.43, 1, 0),
         ring(lambda n: RADII[n] - .15, 8.64, 1, 0))
    detail(buttons, .46, 8.5, 3.9, 3.15, .55)
    detail(buttons, .19, 8.5, 3.9, 3.3, .55)
    detail(buttons, -math.pi/2, 8.5, 11.6, 4.65, .42)
    detail(port, -math.pi/2, 8.5, 9.2, 2.65, .55)
    groups = (front, rear, seam, buttons, port)
    assert all(len(group) % 36 == 0 for group in groups)
    return struct.pack('<5I', *(len(group) // 12 for group in groups)) + b''.join(groups)


if __name__ == '__main__':
    Path(sys.argv[1]).write_bytes(build())
