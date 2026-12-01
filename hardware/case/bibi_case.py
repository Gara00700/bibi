"""Star-shaped case for BIBI (Waveshare ESP32-S3-Touch-AMOLED-1.32).

Run:  ~/.local/share/bibi-tools/bin/python hardware/case/bibi_case.py
Out:  hardware/case/out/*.stl, bibi_case.3mf, preview_*.png

Coordinates: X right, Y up (keyring at the top, USB-C at the bottom),
Z goes from the front face (z=0) into the case towards the back.
All sizes are mm. Board numbers come from the Waveshare dimension drawing.
"""
from __future__ import annotations

import math
import pathlib

import numpy as np
from manifold3d import CrossSection, JoinType, Manifold, Mesh

OUT = pathlib.Path(__file__).with_name("out")
SEG = 96  # circle smoothness

# ---------------------------------------------------------------- parameters
# Board (Waveshare drawing): PCB Ø36.5, glass Ø34.3, glass→PCB back 6.5,
# glass→tallest back part 10.0, M2 holes, BOOT at 18° and PWR at 42° above +X.
BOARD_R = 18.25
CAVITY_R = 19.0            # PCB layer, room for side buttons / USB lip
GLASS_POCKET_R = 17.4      # Ø34.8 pocket for the Ø34.3 glass
GLASS_POCKET_D = 1.3
WINDOW_R = 16.8            # Ø33.6 opening, the 1.32" active area is Ø33.5
WINDOW_CHAMFER = 0.8
FRONT_T = 1.6              # wall in front of the glass
PCB_BACK = 6.5             # glass front → PCB back  (measure your board!)
PARTS_BACK = 10.0          # glass front → highest connector
HOLES = [(15.87, 0.0), (-10.80, 11.04), (-10.80, -11.04)]
BOOT_ANG, PWR_ANG = 18.0, 42.0
BUTTON_Z_FROM_GLASS = 7.8  # side switches sit on the back of the PCB
USB_Z_FROM_GLASS = 8.1
USB_FACE_R = 18.72

# Battery (LiPo with MX1.25 plug), e.g. 402030 ≈ 200 mAh
BATT = dict(w=20.0, h=30.0, t=4.0, cx=1.5, cy=-1.0)

# Case
STAR_TIP, STAR_VALLEY = 37.0, 20.5   # sharp star before rounding
TIP_ROUND, VALLEY_ROUND = 8.0, 5.0
FRONT_EDGE_R = 3.0
BACK_EDGE_R = 1.6
BACK_T = 2.0
SCREW_R_POS = 24.0
SCREW_ARMS = (162.0, 234.0, 306.0)
DECOR = True                          # heart + two dots inlays on the front

Z_GLASS = FRONT_T
Z_PCB_BACK = Z_GLASS + PCB_BACK
Z_PARTS = Z_GLASS + PARTS_BACK + 0.4
Z_SHELL = Z_PARTS + BATT["t"] + 0.5   # shell back plane = cover inner face
Z_TOTAL = Z_SHELL + BACK_T
Z_BTN = Z_GLASS + BUTTON_Z_FROM_GLASS
Z_USB = Z_GLASS + USB_Z_FROM_GLASS


# ---------------------------------------------------------------- outline
def star_outline() -> np.ndarray:
    pts = []
    for i in range(10):
        a = math.radians(90 + i * 36)
        r = STAR_TIP if i % 2 == 0 else STAR_VALLEY
        pts.append((r * math.cos(a), r * math.sin(a)))
    cs = CrossSection([pts])
    cs = cs.offset(-TIP_ROUND, JoinType.Round, circular_segments=SEG)
    cs = cs.offset(TIP_ROUND + VALLEY_ROUND, JoinType.Round, circular_segments=SEG)
    cs = cs.offset(-VALLEY_ROUND, JoinType.Round, circular_segments=SEG)
    poly = max(cs.to_polygons(), key=len)
    poly = np.asarray(poly, float)
    # resample evenly by arc length, start at the top, CCW
    closed = np.vstack([poly, poly[:1]])
    seg = np.linalg.norm(np.diff(closed, axis=0), axis=1)
    s = np.concatenate([[0], np.cumsum(seg)])
    n = 480
    t = np.linspace(0, s[-1], n, endpoint=False)
    res = np.column_stack([np.interp(t, s, closed[:, 0]), np.interp(t, s, closed[:, 1])])
    area = 0.5 * np.sum(res[:, 0] * np.roll(res[:, 1], -1) - np.roll(res[:, 0], -1) * res[:, 1])
    if area < 0:
        res = res[::-1]
    return res


OUTLINE = star_outline()


def outline_normals(p: np.ndarray) -> np.ndarray:
    t = np.roll(p, -1, axis=0) - np.roll(p, 1, axis=0)
    t /= np.linalg.norm(t, axis=1, keepdims=True)
    return np.column_stack([t[:, 1], -t[:, 0]])


NORMALS = outline_normals(OUTLINE)


def outline_radius(angle_deg: float) -> float:
    """Distance from the centre to the outline along a ray."""
    a = math.radians(angle_deg)
    d = np.array([math.cos(a), math.sin(a)])
    proj = OUTLINE @ d
    perp = np.abs(OUTLINE @ np.array([-d[1], d[0]]))
    cand = (proj > 0)
    i = np.argmin(np.where(cand, perp, 1e9))
    return float(proj[i])


def printable_round(u: float, r: float) -> float:
    """Inset at height u from a printed face: round edge, 45° near the bed."""
    if u >= r:
        return 0.0
    circle = r - math.sqrt(max(r * r - (r - u) ** 2, 0.0))
    chamfer = r * (2 - math.sqrt(2)) - u  # 45° line tangent to the circle
    return max(circle, chamfer)


def loft(profile: list[tuple[float, float]]) -> Manifold:
    """Solid from the star outline: profile = [(z, inset), ...] ascending z."""
    n = len(OUTLINE)
    rings = [OUTLINE - d * NORMALS for _, d in profile]
    verts = [np.column_stack([r, np.full(n, z)]) for r, (z, _) in zip(rings, profile)]
    verts = np.vstack(verts + [[[0, 0, profile[0][0]]], [[0, 0, profile[-1][0]]]])
    c0, c1 = len(verts) - 2, len(verts) - 1
    tris = []
    for k in range(len(profile) - 1):
        a0, b0 = k * n, (k + 1) * n
        for i in range(n):
            j = (i + 1) % n
            tris += [(a0 + i, a0 + j, b0 + j), (a0 + i, b0 + j, b0 + i)]
    last = (len(profile) - 1) * n
    for i in range(n):
        j = (i + 1) % n
        tris.append((c0, j, i))
        tris.append((c1, last + i, last + j))
    mesh = Mesh(vert_properties=np.asarray(verts, np.float32), tri_verts=np.asarray(tris, np.uint32))
    m = Manifold(mesh)
    assert m.status().name == "NoError", m.status()
    return m


def cyl(r, z0, z1, x=0.0, y=0.0, r1=None):
    return Manifold.cylinder(z1 - z0, r, r if r1 is None else r1, SEG).translate([x, y, z0])


def radial_rod(r, ang, r_from, r_to, z):
    """Cylinder along a ray from the centre."""
    rod = Manifold.cylinder(r_to - r_from, r, r, 48).rotate([0, 90, 0])  # along +X
    return rod.translate([r_from, 0, z]).rotate([0, 0, ang])


def rounded_box(w, h, rad, z0, z1, cx=0.0, cy=0.0):
    cs = CrossSection.square([w - 2 * rad, h - 2 * rad], center=True)
    cs = cs.offset(rad, JoinType.Round, circular_segments=48).translate([cx, cy])
    return Manifold.extrude(cs, z1 - z0).translate([0, 0, z0])


def heart_cs(size: float) -> CrossSection:
    t = np.linspace(0, 2 * math.pi, 120, endpoint=False)
    x = 16 * np.sin(t) ** 3
    y = 13 * np.cos(t) - 5 * np.cos(2 * t) - 2 * np.cos(3 * t) - np.cos(4 * t)
    pts = np.column_stack([x, y + 2]) * (size / 34.0)
    return CrossSection([pts[::-1].tolist()])  # CCW


# ---------------------------------------------------------------- parts
def front_shell():
    profile = []
    for u in np.linspace(0, FRONT_EDGE_R, 13):
        profile.append((u, printable_round(u, FRONT_EDGE_R)))
    profile.append((Z_SHELL, 0.0))
    body = loft(profile)

    # keyring tab on the top point
    tip = outline_radius(90)
    hole_y = tip + 3.6
    tab_cs = CrossSection.batch_hull([CrossSection.circle(5.2, SEG).translate([0, hole_y]),
                                      CrossSection.circle(5.2, SEG).translate([0, tip - 6.0])])
    z_mid = Z_TOTAL / 2
    tab = Manifold.extrude(tab_cs, 6.0).translate([0, 0, z_mid - 3.0])
    body = body + tab - cyl(2.3, -1, Z_TOTAL + 1, 0, hole_y)

    cut = [
        cyl(WINDOW_R + WINDOW_CHAMFER, -0.01, WINDOW_CHAMFER, r1=WINDOW_R),
        cyl(WINDOW_R, 0, Z_GLASS + 0.01),
        cyl(GLASS_POCKET_R, Z_GLASS, Z_GLASS + GLASS_POCKET_D + 0.01),
        cyl(CAVITY_R, Z_GLASS + GLASS_POCKET_D, Z_SHELL + 0.01),
        rounded_box(BATT["w"] + 1.0, BATT["h"] + 1.0, 1.5, Z_PARTS, Z_SHELL + 0.01,
                    BATT["cx"], BATT["cy"]),
        # USB-C: port opening + recess for the plug overmould
        Manifold.batch_hull([radial_rod(1.9, -90, 17, 30, Z_USB).translate([dx, 0, 0])
                             for dx in (-2.9, 2.9)]),
        Manifold.batch_hull([radial_rod(3.5, -90, USB_FACE_R + 1.1, 40, Z_USB).translate([dx, 0, 0])
                             for dx in (-2.8, 2.8)]),
        # BOOT: paperclip pinhole through the right arm
        radial_rod(0.95, BOOT_ANG, 18, 45, Z_BTN),
        # PWR: plunger channel + counterbore for its flange
        radial_rod(1.65, PWR_ANG, 18, 45, Z_BTN),
        radial_rod(2.65, PWR_ANG, 18, CAVITY_R + 1.5, Z_BTN),
    ]
    for a in SCREW_ARMS:
        x, y = SCREW_R_POS * math.cos(math.radians(a)), SCREW_R_POS * math.sin(math.radians(a))
        cut.append(cyl(0.85, Z_SHELL - 8.0, Z_SHELL + 0.01, x, y))
    shell = body - Manifold.batch_boolean(cut, OpType_add())
    inlays = decor_inlays()
    if inlays is not None:
        shell = shell - inlays
    return shell


def decor_shapes():
    heart = heart_cs(7.5).translate([-21.5, 9.5])
    dots = [CrossSection.circle(2.3, 64).translate([21.0, 7.5]),
            CrossSection.circle(1.7, 64).translate([22.2, 1.8])]
    return [heart] + dots


def decor_inlays():
    if not DECOR:
        return None
    parts = [Manifold.extrude(cs, 0.6) for cs in decor_shapes()]
    return Manifold.batch_boolean(parts, OpType_add())


def back_cover():
    profile = [(Z_SHELL, 0.0)]
    for u in np.linspace(BACK_EDGE_R, 0, 9):
        profile.append((Z_TOTAL - u, printable_round(u, BACK_EDGE_R)))
    cover = loft(profile)
    adds, cuts = [], []
    for a in SCREW_ARMS:
        x, y = SCREW_R_POS * math.cos(math.radians(a)), SCREW_R_POS * math.sin(math.radians(a))
        cuts += [cyl(1.15, Z_SHELL - 1, Z_TOTAL + 1, x, y),
                 cyl(1.15, Z_TOTAL - 0.95, Z_TOTAL + 0.01, x, y, r1=2.15)]
    for x, y in HOLES:   # posts that press the board against the front lip
        adds += [cyl(1.8, Z_PCB_BACK + 0.1, Z_SHELL + 0.01, x, y),
                 cyl(0.8, Z_PCB_BACK - 1.1, Z_PCB_BACK + 0.2, x, y, r1=0.6)]
    cover = cover + Manifold.batch_boolean(adds, OpType_add())
    return cover - Manifold.batch_boolean(cuts, OpType_add())


def pwr_plunger():
    """Built in place (for the assembly); export_rotated() stands it upright."""
    r_out = outline_radius(PWR_ANG)
    inner = CAVITY_R + 0.15
    flange = radial_rod(2.4, PWR_ANG, inner, inner + 1.2, Z_BTN)
    rod = radial_rod(1.4, PWR_ANG, inner + 1.0, r_out + 0.5, Z_BTN)
    a = math.radians(PWR_ANG)
    cap = Manifold.sphere(1.4, 48).translate([(r_out + 0.5) * math.cos(a), (r_out + 0.5) * math.sin(a), Z_BTN])
    return flange + rod + cap


def dummy_board():
    """Rough board volume, only for the clearance check."""
    parts = [
        cyl(17.15, Z_GLASS, Z_GLASS + GLASS_POCKET_D),             # glass
        cyl(BOARD_R, Z_GLASS + GLASS_POCKET_D, Z_PCB_BACK),        # module + PCB
        Manifold.cube([14, 4.4, PARTS_BACK - PCB_BACK]).translate([-7, 9.8, Z_PCB_BACK]),  # 12-pin
        Manifold.cube([9.0, 7.5, 3.2]).translate([-4.5, -USB_FACE_R, Z_PCB_BACK]),      # USB-C
    ]
    return Manifold.batch_boolean(parts, OpType_add())


def battery():
    b = BATT
    return Manifold.cube([b["w"], b["h"], b["t"]], center=True).translate(
        [b["cx"], b["cy"], Z_PARTS + b["t"] / 2 + 0.05])


def OpType_add():
    from manifold3d import OpType
    return OpType.Add


# ---------------------------------------------------------------- export
def to_trimesh(m: Manifold):
    import trimesh
    mesh = m.to_mesh()
    return trimesh.Trimesh(np.asarray(mesh.vert_properties)[:, :3], np.asarray(mesh.tri_verts), process=False)


def main():
    import trimesh
    OUT.mkdir(exist_ok=True)
    shell, cover, plunger = front_shell(), back_cover(), pwr_plunger()
    inlay = decor_inlays()

    # clearance checks
    board = dummy_board()
    for name, part in (("shell", shell), ("cover", cover)):
        v = (part ^ board).volume()
        print(f"board ∩ {name}: {v:.2f} mm³")
    print(f"battery ∩ shell: {(shell ^ battery()).volume():.2f} mm³, ∩ cover: {(cover ^ battery()).volume():.2f}")
    print(f"plunger ∩ shell: {(shell ^ plunger).volume():.2f} mm³")
    print(f"outline: width {np.ptp(OUTLINE[:,0]):.1f}, height {np.ptp(OUTLINE[:,1]):.1f}, "
          f"total depth {Z_TOTAL:.1f}, valley r {outline_radius(54):.1f}, tip r {outline_radius(90):.1f}")
    print(f"PWR channel length {outline_radius(PWR_ANG) - CAVITY_R:.1f}, BOOT pinhole length {outline_radius(BOOT_ANG) - CAVITY_R:.1f}")

    # print orientation: shell face down (as modelled), cover outer face down,
    # plunger standing on its flange.
    t_shell = to_trimesh(shell)
    t_cover = to_trimesh(cover)
    t_cover.apply_transform(trimesh.transformations.rotation_matrix(math.pi, [1, 0, 0]))
    t_cover.apply_translation([0, 0, -t_cover.bounds[0][2]])
    a = math.radians(PWR_ANG)
    inner = CAVITY_R + 0.15
    p = plunger.translate([-inner * math.cos(a), -inner * math.sin(a), -Z_BTN]).rotate([0, 0, -PWR_ANG]).rotate([0, -90, 0])
    t_plunger = to_trimesh(p)
    t_plunger.apply_translation([0, 0, -t_plunger.bounds[0][2]])

    t_shell.export(OUT / "bibi_front_shell.stl")
    t_cover.export(OUT / "bibi_back_cover.stl")
    t_plunger.export(OUT / "bibi_pwr_button.stl")
    if inlay is not None:
        to_trimesh(inlay).export(OUT / "bibi_decor_inlays.stl")

    # 3MF with the shell and inlays aligned for multi-colour printing
    scene = trimesh.Scene()
    scene.add_geometry(t_shell, node_name="front_shell")
    if inlay is not None:
        scene.add_geometry(to_trimesh(inlay), node_name="decor_inlays")
    scene.export(OUT / "bibi_front_multicolor.3mf")

    # assembly meshes for previews
    asm = dict(shell=to_trimesh(shell), cover=to_trimesh(cover), plunger=to_trimesh(plunger),
               inlay=to_trimesh(inlay) if inlay is not None else None,
               board=to_trimesh(board), battery=to_trimesh(battery()))
    cut_x = lambda m: m.trim_by_plane([1, 0, 0], 0.0)
    cut_z = lambda m: m.trim_by_plane([0, 0, -1], -Z_BTN)
    asm["sec_x"] = [(to_trimesh(cut_x(m)), c) for m, c in
                    ((shell, "PURPLE"), (cover, "LILAC"), (board, "BOARD"), (battery(), "BATTERY"))]
    asm["sec_z"] = [(to_trimesh(cut_z(m)), c) for m, c in
                    ((shell, "PURPLE"), (cover, "LILAC"), (plunger, "LILAC"), (board, "BOARD"))]
    import preview
    preview.render_all(asm, OUT)


if __name__ == "__main__":
    import sys
    sys.path.insert(0, str(pathlib.Path(__file__).parent))
    main()
