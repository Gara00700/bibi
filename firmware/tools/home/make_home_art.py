#!/usr/bin/env python3
"""Pixel art of the flat «Пока нас не было»: palette, rooms, props and heroes.

    python3 firmware/tools/home/make_home_art.py

Writes firmware/components/user_app/home_art.c and home_art.h, and preview
sheets to firmware/tools/home/out/. Everything is drawn here from code and
ASCII, so the art is reviewable in Git and reproducible.

The world is 155 x 155 pixels, shown three times larger on the 466 px panel.
Every pixel is an index into one shared palette. Each palette entry has a
light class, so the keychain relights a room (day, night, lamp, garland) by
recomputing 256 colours instead of redrawing pictures.
"""

from pathlib import Path

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1] / "components" / "user_app"
OUT = HERE / "out"
W = H = 155

# --------------------------------------------------------------------------
# Palette. Light classes (keep in sync with home_gfx.h):
NORMAL, LAMPZONE, LAMP, SKY_TOP, SKY_MID, SKY_LOW, STAR, CITY, GARLAND, SCREEN, GLOW = range(11)

PALETTE = [("clear", 0x000000, NORMAL)]
INDEX = {}


def color(name, rgb, cls=NORMAL):
    INDEX[name] = len(PALETTE)
    PALETTE.append((name, rgb, cls))


for name, rgb in [
    ("ink", 0x2A1C22), ("ink_soft", 0x4A3238), ("white", 0xFFFFFF),
    ("skin", 0xF9D2B4), ("skin_d", 0xE5A98A), ("blush", 0xF3908F), ("mouth", 0xB8475A),
    # Sofa: golden braid, pink sweater, lilac trousers.
    ("gold", 0xF6CD62), ("gold_d", 0xD99B3F), ("gold_l", 0xFFF0A8),
    ("pink", 0xF59AB8), ("pink_d", 0xD67097), ("heart", 0xE8506A),
    ("lilac", 0x6E5CA0), ("lilac_d", 0x4F4279),
    # Igor: messy chestnut hair, green cardigan over a white tee, jeans.
    ("brown", 0x8C5634), ("brown_d", 0x5F3722), ("brown_l", 0xB67B4D),
    ("green", 0x4FA48F), ("green_d", 0x377B6A), ("tee", 0xF3EEE4), ("tee_d", 0xCFC6B8),
    ("denim", 0x40466A), ("denim_d", 0x2C304A),
    ("shoe", 0xF4EFE6), ("shoe_d", 0xC6BCAD),
    # Pyjamas (sleep scenes).
    ("pj", 0x9DB8E8), ("pj_d", 0x7592C9), ("pj2", 0xF2B9C9), ("pj2_d", 0xD993AB),
    # Wood and fabric.
    ("plum", 0x6B3F51), ("plum_d", 0x553141), ("plum_l", 0x7D4C5F),
    ("teal", 0x4E7C84), ("teal_d", 0x3E656C), ("teal_l", 0x5F8F96),
    ("floor", 0xB2673F), ("floor_d", 0x8E4F30), ("floor_l", 0xC77C4E),
    ("rug", 0xC95A64), ("rug_d", 0xA74553), ("rug_l", 0xE88A8A),
    ("wood", 0xA0603A), ("wood_d", 0x7A4428), ("wood_l", 0xC37E4F),
    ("sofa", 0xD9616F), ("sofa_d", 0xB0475B), ("sofa_l", 0xF08A8F),
    ("curtain", 0xD24B5A), ("curtain_d", 0xA73647),
    ("frame", 0x4B2B3B), ("sill", 0xE9C38A),
    ("paper", 0xFBE6D3), ("cream", 0xF2DCC0),
    ("plant", 0x60AE6A), ("plant_d", 0x3F8A53), ("plant_l", 0x93D28C),
    ("pot", 0xD9774E), ("pot_d", 0xB05A39),
    ("metal", 0x9AA5B1), ("metal_d", 0x6C7682), ("appl", 0xEAE5DD), ("appl_d", 0xC3BCB1), ("appl_dd", 0x9C958B),
    ("stove", 0x3A3541), ("stove_l", 0x575163),
    ("tile", 0xA6D6DA), ("tile_d", 0x84B9C0), ("tile_l", 0xC9EAEC),
    ("btile", 0xE9DDC8), ("btile_d", 0xCBBBA2),
    ("water", 0x76BBEA), ("water_d", 0x4F93C9),
    ("blanket", 0xF1A86A), ("blanket_d", 0xD4864C), ("blanket_l", 0xFAC892),
    ("pillow", 0xFBF3E6), ("pillow_d", 0xDDD0BF),
    ("cushion", 0x58A890), ("cushion_d", 0x3E816F),
    ("mug_s", 0xF59AB8), ("mug_i", 0x4FA48F),
    ("pancake", 0xE9B45C), ("pancake_d", 0xC48937), ("yolk", 0xFFC93A),
    ("toast", 0xE2A453), ("burnt", 0x5B3A22), ("cheese", 0xFFD966), ("tomato", 0xE5533D),
    ("laptop", 0x9AA3AE), ("laptop_d", 0x6E7783),
    ("bag", 0xD9B57E), ("bag_d", 0xB38E58), ("leaf", 0x7CC46A),
    ("note", 0xFFF4D6), ("steam", 0xEDE7F2),
    ("building", 0x2E2542), ("building_d", 0x241D35),
    ("night_sky", 0x1F1A3A),
]:
    color(name, rgb)

# Wall planks near the lamp brighten when it is on.
for name, rgb in [("plum_lz", 0x6B3F51), ("plum_dlz", 0x553141), ("plum_llz", 0x7D4C5F),
                  ("floor_lz", 0xB2673F), ("floor_dlz", 0x8E4F30), ("floor_llz", 0xC77C4E)]:
    color(name, rgb, LAMPZONE)
color("shade", 0xFFCB63, LAMP)
color("shade_d", 0xE6A13F, LAMP)
color("bulb", 0xFFF2C2, LAMP)
color("sky1", 0x7FB7E6, SKY_TOP)
color("sky2", 0xA9D2EE, SKY_MID)
color("sky3", 0xE7EFE9, SKY_LOW)
color("star", 0xFFF6CF, STAR)
color("citylight", 0xFFD36B, CITY)
color("garland", 0xFFE08A, GARLAND)
color("garland2", 0xFF9EB0, GARLAND)
color("screen", 0x9FE3FF, SCREEN)
color("screen_d", 0x6BB8E0, SCREEN)
color("flame", 0xFF7A45, GLOW)
color("moon", 0xFFF1B8, STAR)
color("iris", 0x2E7A4C)       # Sofa: green eyes
color("iris_l", 0x5DB57B)
color("iris_igor", 0x6A3F2E)  # Igor: brown eyes
color("iris_igor_l", 0xA86B45)
color("lip", 0xE0707E)
color("emote", 0xFFF4E0, GLOW)      # emotes stay readable at night
color("emote_heart", 0xFF6F8E, GLOW)

assert len(PALETTE) <= 256
P = INDEX


# --------------------------------------------------------------------------
# A small index canvas with the few primitives pixel art needs.
class Canvas:
    def __init__(self, w, h, fill=0):
        self.w, self.h = w, h
        self.px = [[fill] * w for _ in range(h)]

    def set(self, x, y, c):
        if 0 <= x < self.w and 0 <= y < self.h:
            self.px[y][x] = P[c] if isinstance(c, str) else c

    def get(self, x, y):
        return self.px[y][x] if 0 <= x < self.w and 0 <= y < self.h else 0

    def rect(self, x0, y0, x1, y1, c):
        """Filled rectangle, inclusive corners."""
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                self.set(x, y, c)

    def box(self, x0, y0, x1, y1, fill, edge="ink"):
        self.rect(x0, y0, x1, y1, edge)
        if x1 - x0 >= 2 and y1 - y0 >= 2:
            self.rect(x0 + 1, y0 + 1, x1 - 1, y1 - 1, fill)

    def hline(self, x0, x1, y, c):
        self.rect(x0, y, x1, y, c)

    def vline(self, x, y0, y1, c):
        self.rect(x, y0, x, y1, c)

    def ellipse(self, cx, cy, rx, ry, c):
        for y in range(int(cy - ry) - 1, int(cy + ry) + 2):
            for x in range(int(cx - rx) - 1, int(cx + rx) + 2):
                if ((x - cx) / max(rx, 0.5)) ** 2 + ((y - cy) / max(ry, 0.5)) ** 2 <= 1.0:
                    self.set(x, y, c)

    def oval(self, cx, cy, rx, ry, fill, edge="ink"):
        self.ellipse(cx, cy, rx + 1, ry + 1, edge)
        self.ellipse(cx, cy, rx, ry, fill)

    def ascii(self, x0, y0, rows, keys):
        for y, row in enumerate(rows):
            for x, ch in enumerate(row):
                if ch in keys and keys[ch]:
                    self.set(x0 + x, y0 + y, keys[ch])

    def outline(self, edge="ink"):
        """Draw an outline around every opaque pixel (for sprites)."""
        mark = []
        for y in range(self.h):
            for x in range(self.w):
                if self.px[y][x] == 0 and any(self.get(x + dx, y + dy) not in (0, P[edge])
                                              for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))):
                    mark.append((x, y))
        for x, y in mark:
            self.set(x, y, edge)

    def crop(self):
        xs = [x for y in range(self.h) for x in range(self.w) if self.px[y][x]]
        ys = [y for y in range(self.h) for x in range(self.w) if self.px[y][x]]
        if not xs:
            return self, 0, 0
        x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
        out = Canvas(x1 - x0 + 1, y1 - y0 + 1)
        for y in range(y0, y1 + 1):
            out.px[y - y0] = self.px[y][x0:x1 + 1]
        return out, x0, y0


def sprite(rows, keys, outline=False):
    c = Canvas(max(len(r) for r in rows) + (2 if outline else 0), len(rows) + (2 if outline else 0))
    c.ascii(1 if outline else 0, 1 if outline else 0, rows, keys)
    if outline:
        c.outline()
    return c


# --------------------------------------------------------------------------
# Heroes. The keychain assembles a hero from these parts each frame: head,
# torso, arms (drawn as short thick lines), legs, and Sofa's braid.
SOFA = {"K": "ink", "Y": "gold", "y": "gold_d", "H": "gold_l", "S": "skin", "s": "skin_d",
        "P": "pink", "p": "pink_d", "R": "heart", "W": "white", "b": "blush"}
IGOR = {"K": "ink", "Y": "brown", "y": "brown_d", "H": "brown_l", "S": "skin", "s": "skin_d",
        "P": "green", "p": "green_d", "T": "tee", "t": "tee_d", "W": "white", "b": "blush"}

# 22 x 19, face looking at the viewer. Eyes, blush and mouth are drawn on top.
SOFA_HEAD_FRONT = [
    "........KKKKKK........",
    "......KKHHYYYYKK......",
    "....KKYHHYYYYYYYKK....",
    "...KYYHYYYYYYYYYYYK...",
    "..KYYHYYYYYYYYYYYYYK..",
    "..KYYYYYYYYYYYYYYYYK..",
    ".KYYYYYYYYYYYYYYYYYYK.",
    ".KYYYYYyYYYYYYYyYYYYK.",
    ".KYYYYySYyYYYyySyYYYK.",
    ".KYYYySSSSyYySSSSSyYK.",
    ".KYYySSSSSSSSSSSSSSYK.",
    ".KYYSSSSSSSSSSSSSSSYK.",
    ".KYySSSSSSSSSSSSSSSyK.",
    ".KYySSSSSSSSSSSSSSSyK.",
    ".KYySSSSSSSSSSSSSSSyK.",
    "..KySSSSSSSSSSSSSSyK..",
    "..KyysSSSSSSSSSSsyyK..",
    "...KKKsSSSSSSSSsKKK...",
    ".....KKKKKKKKKKKK.....",
]
IGOR_HEAD_FRONT = [
    "......K..KKK.K........",
    ".....KYKKYYYKYK.K.....",
    "....KYYYYYHYYYYKYK....",
    "...KYYYHHYYYYYYYYYK...",
    "..KYYYHYYYYYYYYYYYYK..",
    "..KYYYYYYYYYYYYYYYYK..",
    ".KYYYYYYYYYYYYYYYYYYK.",
    ".KYYYyYYYYyYYYYyYYYYK.",
    ".KYYySyYyySyYYySSyYYK.",
    ".KYySSSSSSSSyySSSSyYK.",
    ".KYSSSSSSSSSSSSSSSSYK.",
    "KsKSSSSSSSSSSSSSSSSKsK",
    "KsSSSSSSSSSSSSSSSSSSsK",
    ".KKSSSSSSSSSSSSSSSSKK.",
    "..KSSSSSSSSSSSSSSSSK..",
    "..KSSSSSSSSSSSSSSSSK..",
    "...KsSSSSSSSSSSSSsK...",
    "....KKsSSSSSSSSsKK....",
    "......KKKKKKKKKK......",
]
# Three-quarter view looking right; the keychain mirrors it for the left.
SOFA_HEAD_SIDE = [
    ".......KKKKKK.........",
    ".....KKYYHHYYKK.......",
    "....KYYYYYHHYYYKK.....",
    "...KYYYYYYYYHYYYYK....",
    "..KYYYYYYYYYYYYYYYK...",
    "..KYYYYYYYYYYYYYYYYK..",
    ".KYYYYYYYYYYYYYYYYYK..",
    ".KYYYYYYYYYYYYyYYYyYK.",
    ".KYYYYYYYYYYyySSyySYK.",
    ".KYYYYYYYYYySSSSSSSSK.",
    ".KYYYYYYYYySSSSSSSSSK.",
    ".KYYYYYYYYySSSSSSSSSSK",
    ".KyYYYYYYYySSSSSSSSSK.",
    ".KyYYYYYYYYsSSSSSSSSK.",
    ".KyyYYYYYYYsSSSSSSSK..",
    "..KyyYYYYYYKsSSSSSSK..",
    "...KKyyyyyyKKsSSSsK...",
    ".....KKKKKK..KKKKK....",
]
IGOR_HEAD_SIDE = [
    ".........K.KKK........",
    ".....K.KKYKYYYKK......",
    "....KYKYYYYYHYYYK.....",
    "...KYYYYYYYYYHYYYK....",
    "..KYYYYYYYYYYYYYYYK...",
    "..KYYYYYYYYYYYYYYYYK..",
    ".KYYYYYYYYYYYYYYYYYK..",
    ".KYYYYYYYYYYyYYYYyYYK.",
    ".KYYYYYYYYYySSyySSSyK.",
    ".KYYYYYYYyySSSSSSSSSK.",
    ".KYYYYYYKsKSSSSSSSSSK.",
    ".KYYYYYYKssKSSSSSSSSSK",
    ".KyYYYYYKsKSSSSSSSSSK.",
    "..KyYYYYYKSSSSSSSSSSK.",
    "...KyyYYYKSSSSSSSSSK..",
    "....KKKKKKsSSSSSSSK...",
    "..........KKsSSSsK....",
    "............KKKKK.....",
]
# Back of the head, for walking into a door or facing the mirror.
SOFA_HEAD_BACK = [
    "........KKKKKK........",
    "......KKYYHHYYKK......",
    "....KKYYYHHYYYYYKK....",
    "...KYYYYHYYYYYYYYYK...",
    "..KYYYYYYYYYYYYYYYYK..",
    "..KYYYYYYYYYYYYYYYYK..",
    ".KYYYYYYYYYYYYYYYYYYK.",
    ".KYYYYYYYYyyYYYYYYYYK.",
    ".KYYYYYYYyYYyYYYYYYYK.",
    ".KYYYYYYyYYYYyYYYYYYK.",
    ".KYYYYYYYYYYYYYYYYYYK.",
    ".KYYYYYYYYYYYYYYYYYYK.",
    ".KyYYYYYYYYYYYYYYYYyK.",
    ".KyYYYYYYYYYYYYYYYYyK.",
    ".KyyYYYYYYYYYYYYYYyyK.",
    "..KyyYYYYYYYYYYYYyyK..",
    "..KKyyyyyyyyyyyyyyKK..",
    "....KKKKKKKKKKKKKK....",
]
IGOR_HEAD_BACK = [
    "......K..KKK.K........",
    ".....KYKKYYYKYK.K.....",
    "....KYYYYYHYYYYKYK....",
    "...KYYYYYYYYYYYYYYK...",
    "..KYYYYYYYYYYYYYYYYK..",
    "..KYYYYYYHYYYYYYYYYK..",
    ".KYYYYYYHYYYYYYYYYYYK.",
    ".KYYYYYYYYYYYYYYYYYYK.",
    ".KYYYYYYYYYYYYYYYYYYK.",
    ".KYyYYYYYYYYYYYYYYyYK.",
    ".KYyyYYYYyYYYYyYYyyYK.",
    "KsKyyyYyyyyYYyyyyyyKsK",
    "KsKKyyyyyyyyyyyyyyKKsK",
    ".KKSKKKyyyyyyyyKKKSKK.",
    "...KSSSKKKKKKKKSSSK...",
    "....KKsSSSSSSSSsKK....",
    "......KKKKKKKKKK......",
]
# Torso, 16 x 11, neck at the top centre. Shoulders at x 3 and 12, y 2.
SOFA_TORSO_FRONT = [
    "......KSSK......",
    "...KKKPSSPKKK...",
    "..KPPPPPPPPPPK..",
    ".KPPPPPPPPPPPPK.",
    ".KPPPPPRPRPPPPK.",
    ".KPPPPRRRRRPPPK.",
    ".KpPPPPRRRPPPpK.",
    ".KpPPPPPRPPPPpK.",
    ".KppPPPPPPPPppK.",
    ".KKppppppppppKK.",
    "..KKKKKKKKKKKK..",
]
IGOR_TORSO_FRONT = [
    "......KSSK......",
    "...KKKPTTPKKK...",
    "..KPPPPTTPPPPK..",
    ".KPPPPPTTPPPPPK.",
    ".KPPPPPTTPPPPPK.",
    ".KPPPPKTTKPPPPK.",
    ".KpPPPPTTPPPPpK.",
    ".KpPPPKTTKPPPpK.",
    ".KppPPPTTPPPppK.",
    ".KKpppptTppppKK.",
    "..KKKKKKKKKKKK..",
]
SOFA_TORSO_SIDE = [
    ".....KSSK.......",
    "...KKPSSPKK.....",
    "..KPPPPPPPPK....",
    "..KPPPPPPPPPK...",
    "..KPPPPPPPRPK...",
    "..KPPPPPPRRRK...",
    "..KpPPPPPPRPK...",
    "..KpPPPPPPPPK...",
    "..KppPPPPPPpK...",
    "..KKpppppppKK...",
    "...KKKKKKKKK....",
]
IGOR_TORSO_SIDE = [
    ".....KSSK.......",
    "...KKPTTPKK.....",
    "..KPPPPTTTPK....",
    "..KPPPPPTTTPK...",
    "..KPPPPPTTTPK...",
    "..KPPPPPKTTPK...",
    "..KpPPPPPTTPK...",
    "..KpPPPPKTTPK...",
    "..KppPPPPTTpK...",
    "..KKpppppttKK...",
    "...KKKKKKKKK....",
]
SOFA_TORSO_BACK = [
    "......KSSK......",
    "...KKKPPPPKKK...",
    "..KPPPPPPPPPPK..",
    ".KPPPPPPPPPPPPK.",
    ".KPPPPPPPPPPPPK.",
    ".KPPPPPPPPPPPPK.",
    ".KpPPPPPPPPPPpK.",
    ".KpPPPPPPPPPPpK.",
    ".KppPPPPPPPPppK.",
    ".KKppppppppppKK.",
    "..KKKKKKKKKKKK..",
]
IGOR_TORSO_BACK = SOFA_TORSO_BACK
# Sofa's loose hair: behind the shoulders in front view, down the back from the
# side and over the back from behind.
SOFA_HAIR_FRONT = [
    "KYYYK............KYYYK",
    "KYYyK............KyYYK",
    "KYyYK............KYyYK",
    "KYYyK............KyYYK",
    "KyYYK............KYYyK",
    "KYYyK............KyYYK",
    "KYyYK............KYyYK",
    "KYYyK............KyYYK",
    ".KYyYK..........KYyYK.",
    ".KyYK............KYyK.",
    "..KYK............KYK..",
    "..KK..............KK..",
]
SOFA_HAIR_SIDE = [
    ".KYYK.",
    "KYYyYK",
    "KYyYYK",
    "KYYyYK",
    "KyYYYK",
    "KYYyK.",
    "KYyYK.",
    "KYYyK.",
    ".KYyK.",
    ".KyK..",
    "..K...",
]
SOFA_HAIR_BACK = [
    "KYYYYYYYYYYYYYYYYK",
    "KYYyYYYYyYYYYyYYYK",
    "KYyYYYYyYYYYyYYYYK",
    "KYYYYyYYYYyYYYyYYK",
    ".KYYyYYYyYYYyYYYK.",
    ".KYyYYYyYYYyYYYyK.",
    "..KYYYyYYYyYYYK...",
    "...KYyYYYyYYYK....",
    "....KKKKKKKKKK....",
]
# Sleeping in bed: the head on the pillow, seen from the front with closed eyes
# is the front head; the blanket is a prop. Pyjama torsos replace the outfit at
# night.
PJ_KEYS_S = dict(SOFA, P="pj2", p="pj2_d", R="pj2_d")
PJ_KEYS_I = dict(IGOR, P="pj", p="pj_d", T="pj", t="pj_d")


# --------------------------------------------------------------------------
# Props drawn over the rooms by the keychain, depending on what happens.
PROP_KEYS = {
    "K": "ink", "W": "white", "w": "pillow_d", "M": "metal", "m": "metal_d", "Y": "pancake", "y": "pancake_d",
    "O": "yolk", "T": "toast", "B": "burnt", "S": "mug_s", "I": "mug_i", "s": "steam", "L": "laptop",
    "l": "laptop_d", "C": "screen", "c": "screen_d", "R": "heart", "r": "rug_l", "G": "green", "g": "green_d",
    "P": "pink", "p": "pink_d", "A": "bag", "a": "bag_d", "E": "leaf", "N": "note", "F": "water",
    "f": "water_d", "Z": "shoe", "z": "shoe_d", "D": "denim", "d": "lilac", "X": "stove", "x": "stove_l",
    "Q": "flame", "U": "cushion", "u": "cushion_d", "H": "gold", "h": "brown", "V": "paper", "v": "cream",
    "o": "tomato", "e": "cheese", "j": "blanket", "J": "blanket_d", "k": "blanket_l", "q": "pillow",
    "!": "emote", "*": "emote_heart",
}
PROPS = {
    "plate": ["KKKKKKKK", "KWWWWWWK", ".KwwwwK."],
    "pancake": [".KKKK.", "KYYYyK", ".KKKK."],
    "pan": ["......KKKKKK", "KKKKKKMMMMMMK", ".....KmmmmmK.", "......KKKKK.."],
    "egg": [".KKK.", "KWOWK", ".KWK."],
    "toast": ["KKKK", "KTTK", "KTTK", "KKKK"],
    "toast_burnt": ["KKKK", "KTBK", "KTBK", "KKKK"],
    "toast_half": ["KKK", "KTK", "KKK"],
    "mug_s": [".KKKK.", "KSSSSKK", "KSSSSKK", "KSSSSK.", ".KKKK."],
    "mug_i": [".KKKK.", "KIIIIKK", "KIIIIKK", "KIIIIK.", ".KKKK."],
    "steam": [".s.", "s..", ".s.", "..s"],
    "laptop": [".KKKKKKKKK.", ".KCCCCCCCK.", ".KCccCCcCK.", ".KCCCCCCCK.", "KKKKKKKKKKK", "KLLLLLLLLLK",
               "KKKKKKKKKKK"],
    # From the viewer's side of the desk, the open laptop shows its silver lid.
    "laptop_off": ["..KKKKKKKKKKK..",
                   ".KwLLLLLLLLLLK.",
                   ".KwLLLLLlLLLLK.",
                   ".KwLLLllLLLLLK.",
                   ".KLLLLlllLLLLK.",
                   ".KLLLLLllLLLLK.",
                   ".KLLLLLLLLLLlK.",
                   "KKlllllllllllKK",
                   ".KKKKKKKKKKKKK."],
    "heart": [".KK.KK.", "K**K**K", "K*****K", ".K***K.", "..K*K..", "...K..."],
    "heart_s": [".K.K.", "K*K*K", ".K*K.", "..K.."],
    "note": ["..KKK", "..K!K", "..K.K", "KKK.K", "K!K..", "KKK.."],
    "zzz": ["KKKKKK", "K!!!!K", "KKK!KK", ".K!KKK", "K!!!!K", "KKKKKK"],
    "bang": ["KKK", "K!K", "K!K", "K!K", "KKK", "K!K", "KKK"],
    "question": [".KKKK.", "KK!!KK", "K!KK!K", "KKK!KK", "..K!K.", "..KKK.", "..K!K.", "..KKK."],
    "bag": [".KK.KK.", ".K.K.K.", "KEKEKEK", "KAAAAAK", "KAaAAAK", "KAAAaAK", "KAAAAAK", "KKKKKKK"],
    "shoes_s": [".KKK.KKK", "KdddKdddK", "KKKKKKKKK"],
    "shoes_i": [".KKK.KKK", "KDDDKDDDK", "KKKKKKKKK"],
    "foam": [".KK.", "KWWK", "KWWK", ".KK."],
    "foam_s": ["KK", "KK"],
    "brush_s": ["P", "P", "K", "K", "K"],
    "brush_i": ["G", "G", "K", "K", "K"],
    "drop": [".F.", "FfF", ".F."],
    "pizza": [".KKKKKK.", "KeoeeoeK", ".KeeoeK.", "..KeeK..", "...KK..."],
    "book": ["KKKKKKK", "KVVKvvK", "KVVKvvK", "KKKKKKK"],
    "pillow_i": [".KKKKKKKK.", "KUUUUUUUUK", "KUuUUUUuUK", "KUUUUUUUUK", ".KKKKKKKK."],
    "crumbs": ["K.K", ".K."],
    "key": ["KKK...", "KMKKKK", "KKK.KK"],
    "spark": [".W.", "WWW", ".W."],
    "ring": [".WWW.", "W...W", "W...W", "W...W", ".WWW."],
    "pancake_head": [".KKKK.", "KYYYYK", "KyYYyK"],
    "phone": ["KKKK", "KCCK", "KccK", "KCCK", "KKKK"],
    "flowers": [".RK.KP.", "RHRKPHP", ".RKGKP.", "..KGK..", "..KGK..", "..KGK..", "...K..."],
    "present_a": ["..K.K..", ".K.H.K.", "KKKHKKK", "KRRHRRK", "KRRHRRK", "KKKKKKK"],
    "present_b": [".K.K.", "KKHKK", "KGHGK", "KGHGK", "KKKKK"],
    "gift_box": ["...KK.KK...", "..K**K**K..", "...K***K...", "KKKKK*KKKKK", "KPPPP*PPPPK", "KKKKK*KKKKK",
                 ".KPPP*PPPK.", ".KPpP*PpPK.", ".KPPP*PPPK.", ".KpPP*PPpK.", ".KKKKKKKKK."],
    "gift_open": ["K.........K", ".K.......K.", "KKKKK*KKKKK", ".KPPP*PPPK.", ".KPpP*PpPK.", ".KPPP*PPPK.",
                  ".KpPP*PPpK.", ".KKKKKKKKK."],
    "sweat": [".F.", "FfF", ".f."],
    "front_open": ["K" * 13] + ["K" + "x" * 11 + "K"] * 48 + ["K" * 13],
}

# --------------------------------------------------------------------------
# Rooms. Floor starts at y 88. Doorways at the edges lead to the next room.
FLOOR_Y = 88


def planks_wall(c, x0, x1, y0, y1, base, dark, light, step=8, seed=0):
    c.rect(x0, y0, x1, y1, base)
    for x in range(x0, x1 + 1):
        if (x - x0 + seed) % step == 0:
            c.vline(x, y0, y1, dark)
        elif (x - x0 + seed) % step == 1:
            c.vline(x, y0, y1, light)
    for x in range(x0, x1 + 1, step):
        k = (x * 7 + seed) % 23 + y0 + 6
        if k < y1:
            c.set(x + 3, k, dark)


def planks_floor(c, y0, y1, base, dark, light):
    c.rect(0, y0, W - 1, y1, base)
    y = y0
    row = 0
    while y <= y1:
        c.hline(0, W - 1, y, dark)
        off = (row * 17) % 31
        for x in range(off, W, 31):
            c.vline(x, y, min(y + 6, y1), dark)
            c.set(x + 1, y + 1, light)
        c.hline(0, W - 1, y + 1, light) if row % 2 else None
        y += 7
        row += 1


def baseboard(c, y, color_):
    c.hline(0, W - 1, y, "ink")
    c.hline(0, W - 1, y - 1, color_)
    c.hline(0, W - 1, y - 2, color_)


def window(c, x0, y0, x1, y1, city=True, curtains=True):
    c.rect(x0 - 2, y0 - 2, x1 + 2, y1 + 2, "frame")
    c.rect(x0 - 3, y0 - 3, x1 + 3, y0 - 3, "ink")
    c.rect(x0, y0, x1, y1, "sky1")
    h = y1 - y0
    c.rect(x0, y0 + h // 3, x1, y1, "sky2")
    c.rect(x0, y0 + 2 * h // 3, x1, y1, "sky3")
    for sx, sy in [(4, 4), (11, 9), (20, 3), (27, 7), (6, 13), (17, 12), (30, 14), (24, 16)]:
        if x0 + sx < x1 and y0 + sy < y0 + h // 2 + 3:
            c.set(x0 + sx, y0 + sy, "star")
    if city:
        import random
        rnd = random.Random(x0 * 31 + y0)
        x = x0
        while x <= x1:
            bw = rnd.randint(4, 7)
            bh = rnd.randint(h // 4, h // 2)
            c.rect(x, y1 - bh, min(x + bw - 1, x1), y1, "building")
            for wy in range(y1 - bh + 2, y1, 3):
                for wx in range(x + 1, min(x + bw - 1, x1), 2):
                    if rnd.random() < 0.55:
                        c.set(wx, wy, "citylight")
            x += bw + rnd.randint(0, 1)
    mx, my = (x0 + x1) // 2, (y0 + y1) // 2
    c.vline(mx, y0, y1, "frame")
    c.hline(x0, x1, my, "frame")
    c.rect(x0 - 4, y1 + 2, x1 + 4, y1 + 4, "sill")
    c.hline(x0 - 4, x1 + 4, y1 + 5, "ink")
    if curtains:
        for side in (0, 1):
            cx = x0 - 6 if side == 0 else x1 + 1
            c.rect(cx, y0 - 5, cx + 5, y1 + 8, "curtain")
            for k in range(0, 6, 2):
                c.vline(cx + k + (1 if side else 0), y0 - 4, y1 + 7, "curtain_d")
            c.vline(cx if side == 0 else cx + 5, y0 - 5, y1 + 8, "ink")
        c.hline(x0 - 9, x1 + 9, y0 - 6, "ink")
        c.hline(x0 - 9, x1 + 9, y0 - 5, "wood_d")


def moon(c, x, y):
    c.ellipse(x, y, 3, 3, "moon")
    c.ellipse(x + 2, y - 1, 2.4, 2.4, "sky1")


def garland(c, x0, x1, y, sag=5):
    import math
    pts = []
    for x in range(x0, x1 + 1):
        t = (x - x0) / (x1 - x0)
        yy = y + int(round(sag * math.sin(math.pi * t)))
        c.set(x, yy, "ink_soft")
        pts.append((x, yy))
    for i, (x, yy) in enumerate(pts[3::7]):
        c.set(x, yy + 1, "garland" if i % 2 == 0 else "garland2")
        c.set(x, yy + 2, "garland" if i % 2 == 0 else "garland2")


def doorway(c, side, y0=40):
    """An open doorway at the left or right edge of the room."""
    if side == "left":
        x0, x1 = 0, 12
    else:
        x0, x1 = W - 13, W - 1
    c.rect(x0, y0, x1, FLOOR_Y + 1, "frame")
    c.rect(x0 + (1 if side == "left" else 2), y0 + 2, x1 - (2 if side == "left" else 1), FLOOR_Y, "building_d")
    c.vline(x1 if side == "left" else x0, y0, FLOOR_Y + 1, "ink")
    c.hline(x0, x1, y0, "ink")


def plant(c, x, y):
    c.box(x - 6, y - 8, x + 6, y, "pot")
    c.hline(x - 5, x + 5, y - 7, "pot_d")
    for (dx, dy, r) in [(0, -16, 5), (-5, -12, 4), (5, -12, 4), (-3, -21, 3), (3, -20, 3)]:
        c.oval(x + dx, y - 8 + dy + 8 - 4, r, r - 1, "plant")
    for (dx, dy) in [(-2, -15), (3, -18), (-5, -11), (5, -10)]:
        c.set(x + dx, y + dy - 2, "plant_l")
        c.set(x + dx + 1, y + dy - 1, "plant_d")


def heart_frame(c, x, y):
    c.box(x, y, x + 15, y + 17, "paper", "frame")
    c.rect(x + 1, y + 1, x + 14, y + 1, "sill")
    c.ascii(x + 4, y + 5, [".KK.KK.", "KRRKRRK", "KRRRRRK", ".KRRRK.", "..KRK..", "...K..."],
            {"K": "ink", "R": "heart"})


def lamp(c, x, top, foot):
    """Floor lamp: x is the pole, top the shade's top, foot the floor."""
    c.rect(x - 9, top, x + 9, top + 11, "shade")
    for k in range(-9, 10, 3):
        c.vline(x + k, top + 2, top + 11, "shade_d")
    c.hline(x - 9, x + 9, top, "ink")
    c.hline(x - 10, x + 10, top + 11, "ink")
    c.vline(x - 9, top, top + 11, "ink")
    c.vline(x + 9, top, top + 11, "ink")
    c.rect(x - 3, top + 12, x + 3, top + 13, "bulb")
    c.vline(x, top + 12, foot - 2, "frame")
    c.vline(x + 1, top + 14, foot - 2, "ink")
    c.rect(x - 5, foot - 2, x + 5, foot, "frame")
    c.hline(x - 5, x + 5, foot, "ink")
    # The pull switch the prologue lights up.
    c.vline(x + 7, top + 12, top + 18, "ink_soft")
    c.set(x + 7, top + 19, "sill")


def lampzone(c, cx, cy, r):
    """Give wall and floor pixels near the lamp their lamp-lit twins."""
    swap = {P["plum"]: P["plum_lz"], P["plum_d"]: P["plum_dlz"], P["plum_l"]: P["plum_llz"],
            P["floor"]: P["floor_lz"], P["floor_d"]: P["floor_dlz"], P["floor_l"]: P["floor_llz"]}
    for y in range(H):
        for x in range(W):
            if (x - cx) ** 2 + ((y - cy) * 1.25) ** 2 <= r * r and c.px[y][x] in swap:
                c.px[y][x] = swap[c.px[y][x]]


def room_kitchen():
    c = Canvas(W, H)
    planks_wall(c, 0, W - 1, 0, FLOOR_Y, "teal", "teal_d", "teal_l", 9, 3)
    planks_floor(c, FLOOR_Y + 1, H - 1, "floor", "floor_d", "floor_l")
    baseboard(c, FLOOR_Y, "wood_d")
    window(c, 60, 20, 94, 46, city=True, curtains=False)
    # Short café curtain and a little shelf.
    c.rect(58, 18, 96, 22, "curtain")
    for x in range(58, 97, 3):
        c.set(x, 23, "curtain_d")
    c.hline(57, 97, 17, "ink")
    # Fridge.
    c.box(14, 30, 38, FLOOR_Y + 2, "appl")
    c.hline(15, 37, 52, "ink")
    c.vline(35, 36, 46, "appl_dd")
    c.vline(35, 56, 66, "appl_dd")
    c.rect(15, 31, 16, FLOOR_Y + 1, "white")
    c.ascii(20, 36, ["KK.", "KRK", ".K."], {"K": "ink", "R": "heart"})
    c.box(26, 40, 31, 45, "paper", "ink")
    # Counter with the sink under the window.
    c.box(40, 60, 140, FLOOR_Y + 2, "wood")
    c.rect(40, 60, 140, 63, "cream")
    c.hline(40, 140, 60, "ink")
    c.hline(40, 140, 64, "ink")
    for x in (64, 88, 112):
        c.box(x - 10, 67, x + 10, FLOOR_Y - 1, "wood_l", "wood_d")
        c.rect(x - 1, 70, x + 1, 71, "ink")
    c.box(64, 58, 90, 62, "metal", "ink")
    c.rect(66, 59, 88, 61, "metal_d")
    c.vline(77, 52, 58, "ink")
    c.hline(77, 81, 52, "ink")
    c.set(81, 53, "ink")
    # Stove with the hood.
    c.box(104, 56, 132, 63, "stove", "ink")
    c.rect(107, 58, 113, 59, "stove_l")
    c.rect(122, 58, 128, 59, "stove_l")
    c.box(104, 64, 132, FLOOR_Y + 2, "stove_l", "ink")
    c.box(108, 68, 128, 82, "stove", "ink")
    c.hline(110, 126, 70, "stove_l")
    c.box(106, 22, 130, 32, "appl", "ink")
    c.rect(110, 33, 126, 36, "appl_d")
    c.hline(110, 126, 36, "ink")
    # Shelf with jars.
    c.rect(42, 34, 54, 35, "wood_d")
    c.hline(42, 54, 36, "ink")
    for x, col in ((43, "tomato"), (48, "cheese")):
        c.box(x, 28, x + 4, 33, col, "ink")
    doorway(c, "right")
    # Table and chairs in front.
    c.box(48, 104, 106, 110, "wood", "ink")
    c.hline(49, 105, 105, "wood_l")
    for x in (52, 101):
        c.box(x, 110, x + 3, 128, "wood_d", "ink")
    for x in (34, 110):
        c.box(x, 108, x + 10, 112, "wood_l", "ink")
        c.box(x + 1, 112, x + 3, 126, "wood_d", "ink")
        c.box(x + 7, 112, x + 9, 126, "wood_d", "ink")
    c.box(34 - 0, 92, 36, 108, "wood_d", "ink")
    c.box(118, 92, 120, 108, "wood_d", "ink")
    plant(c, 146, 128) if False else None
    return c


def room_hall():
    c = Canvas(W, H)
    planks_wall(c, 0, W - 1, 0, FLOOR_Y, "plum", "plum_d", "plum_l", 8, 0)
    planks_floor(c, FLOOR_Y + 1, H - 1, "floor", "floor_d", "floor_l")
    baseboard(c, FLOOR_Y, "wood_d")
    lampzone(c, 112, 62, 30)
    doorway(c, "left")
    doorway(c, "right")
    # Front door between the lamp and the bathroom doorway.
    c.box(122, 34, 140, FLOOR_Y + 1, "wood", "ink")
    c.box(125, 38, 137, 58, "wood_l", "wood_d")
    c.box(125, 62, 137, 84, "wood_l", "wood_d")
    c.rect(136, 62, 137, 63, "sill")
    c.rect(122, 89, 141, 90, "rug_d")
    # Window with the city, curtains and the garland.
    window(c, 68, 22, 100, 50, city=True)
    moon(c, 93, 28)
    garland(c, 18, 140, 8, 6)
    heart_frame(c, 30, 24)
    # Bed against the wall on the left.
    c.box(12, 54, 58, 74, "wood", "ink")
    c.box(15, 57, 55, 72, "wood_l", "wood_d")
    c.box(12, 70, 58, 100, "pillow", "ink")
    c.box(13, 98, 57, 104, "wood_d", "ink")
    c.box(15, 64, 33, 73, "pillow", "ink")
    c.box(37, 64, 55, 73, "pillow", "ink")
    c.hline(16, 32, 72, "pillow_d")
    c.hline(38, 54, 72, "pillow_d")
    # Sofa under the window.
    c.box(62, 64, 108, 82, "sofa", "ink")
    c.hline(63, 107, 65, "sofa_l")
    c.box(60, 72, 66, 94, "sofa_d", "ink")
    c.box(104, 72, 110, 94, "sofa_d", "ink")
    c.box(66, 80, 104, 94, "sofa", "ink")
    c.hline(67, 103, 81, "sofa_l")
    c.vline(85, 81, 93, "sofa_d")
    c.rect(63, 95, 65, 97, "wood_d")
    c.rect(105, 95, 107, 97, "wood_d")
    lamp(c, 115, 42, FLOOR_Y + 6)
    # Rug in front.
    c.oval(85, 122, 40, 11, "rug")
    c.ellipse(85, 122, 34, 8, "rug_l")
    c.ellipse(85, 122, 32, 7, "rug")
    for x in range(53, 118, 6):
        c.set(x, 122, "rug_l")
    # Desk with the laptop in the front left.
    c.box(10, 112, 44, 117, "wood", "ink")
    c.hline(11, 43, 113, "wood_l")
    c.box(12, 117, 15, 134, "wood_d", "ink")
    c.box(39, 117, 42, 134, "wood_d", "ink")
    # Little side table with the two mugs from the first evening.
    c.box(132, 100, 146, 104, "wood", "ink")
    c.box(137, 104, 141, 120, "wood_d", "ink")
    return c


def room_bath():
    c = Canvas(W, H)
    # Tiles: light above, a darker band below.
    c.rect(0, 0, W - 1, FLOOR_Y, "tile_l")
    for y in range(0, FLOOR_Y, 7):
        c.hline(0, W - 1, y, "tile")
    for y in range(0, FLOOR_Y, 7):
        off = 0 if (y // 7) % 2 else 4
        for x in range(off, W, 8):
            c.vline(x, y, y + 6, "tile")
    c.rect(0, 62, W - 1, FLOOR_Y, "tile")
    for y in range(62, FLOOR_Y, 6):
        c.hline(0, W - 1, y, "tile_d")
    c.hline(0, W - 1, 61, "ink")
    # Floor tiles in a checker pattern.
    for y in range(FLOOR_Y + 1, H):
        for x in range(W):
            c.set(x, y, "btile" if ((x // 9) + ((y - FLOOR_Y) // 7)) % 2 else "btile_d")
    baseboard(c, FLOOR_Y, "tile_d")
    doorway(c, "left")
    # Mirror and sink.
    c.box(18, 24, 42, 50, "tile_l", "frame")
    c.rect(20, 26, 40, 48, "sky2")
    c.vline(24, 28, 34, "white")
    c.vline(26, 28, 31, "white")
    c.box(16, 56, 44, 62, "appl", "ink")
    c.rect(22, 57, 38, 59, "appl_d")
    c.vline(30, 50, 56, "metal_d")
    c.box(20, 62, 40, FLOOR_Y + 1, "wood_l", "ink")
    c.vline(30, 63, FLOOR_Y, "wood_d")
    c.rect(28, 72, 29, 73, "ink")
    c.rect(31, 72, 32, 73, "ink")
    # Toilet cabin; the door is a prop that opens and closes.
    c.box(50, 30, 80, FLOOR_Y + 1, "tile_d", "ink")
    c.rect(51, 31, 79, FLOOR_Y, "tile")
    c.box(58, 62, 72, 72, "appl", "ink")
    c.box(60, 70, 70, FLOOR_Y, "appl", "ink")
    c.box(59, 52, 71, 61, "appl", "ink")
    c.ascii(62, 34, ["KKKKK", "KVVVK", "KVRVK", "KVVVK", "KKKKK"], {"K": "ink", "V": "paper", "R": "heart"})
    # Laundry basket.
    c.box(84, 72, 96, FLOOR_Y + 2, "wood_l", "ink")
    for x in range(86, 96, 3):
        c.vline(x, 74, FLOOR_Y + 1, "wood_d")
    c.ascii(86, 68, [".KKK.", "KPPPKK", "KPpPPK"], {"K": "ink", "P": "pink", "p": "pink_d"})
    # Shower: tray, pipe and rail. The curtain is a prop.
    c.box(100, 84, 142, 92, "appl", "ink")
    c.rect(102, 85, 140, 86, "appl_d")
    c.vline(132, 18, 34, "metal_d")
    c.hline(124, 132, 18, "metal_d")
    c.box(120, 34, 132, 37, "metal", "ink")
    c.hline(98, 144, 14, "ink")
    c.hline(98, 144, 15, "metal")
    # High window.
    c.box(84, 18, 96, 34, "sky2", "frame")
    c.rect(85, 19, 95, 25, "sky1")
    c.vline(90, 18, 34, "frame")
    plant(c, 146, 98)
    return c


ROOMS = {"kitchen": room_kitchen(), "hall": room_hall(), "bath": room_bath()}


def dynamic_props():
    """Large props drawn by the keychain over the rooms (state dependent)."""
    out = {}
    # Toilet door, closed.
    d = Canvas(31, 59)
    d.box(0, 0, 30, 58, "wood_l", "ink")
    d.box(3, 4, 27, 54, "wood", "wood_d")
    d.rect(24, 28, 26, 30, "metal")
    d.ascii(11, 10, ["KKKKKKK", "K.K.K.K", "KKKKKKK"], {"K": "ink"})
    out["toilet_door"] = d
    # Shower curtain, closed and open.
    sc = Canvas(42, 70)
    for x in range(42):
        col = "pink" if (x // 4) % 2 else "paper"
        sc.vline(x, 1, 69, col)
    for x in range(0, 42, 4):
        sc.set(x, 0, "metal_d")
    for x in range(0, 42, 8):
        sc.vline(x, 1, 69, "pink_d" if (x // 4) % 2 else "cream")
    sc.vline(0, 0, 69, "ink")
    sc.vline(41, 0, 69, "ink")
    sc.hline(0, 41, 69, "ink")
    out["curtain_closed"] = sc
    so = Canvas(10, 70)
    for x in range(10):
        so.vline(x, 1, 69, "pink" if x % 4 < 2 else "paper")
    so.vline(0, 0, 69, "ink")
    so.vline(9, 0, 69, "ink")
    so.hline(0, 9, 69, "ink")
    out["curtain_open"] = so
    # Blanket on the bed: made, rumpled, pulled to one side.
    for name, shape in (("blanket", 0), ("blanket_left", -1), ("blanket_right", 1), ("blanket_messy", 2)):
        b = Canvas(52, 34)
        for y in range(34):
            for x in range(52):
                inside = 2 <= x <= 49 and 4 <= y <= 31
                if shape == -1:
                    inside = inside and x <= 30 + y // 3
                if shape == 1:
                    inside = inside and x >= 20 - y // 3
                if shape == 2:
                    inside = inside and not (x > 34 and y < 12)
                if inside:
                    b.set(x, y, "blanket")
        for y in range(6, 32, 5):
            for x in range(4, 50, 2):
                if b.get(x, y) == P["blanket"]:
                    b.set(x, y, "blanket_d")
        for x in range(52):
            for y in range(34):
                if b.get(x, y) and b.get(x, y - 1) == 0:
                    b.set(x, y, "blanket_l")
        b.outline()
        out[name] = b
    return out


BIG_PROPS = dynamic_props()


# --------------------------------------------------------------------------
# The prologue's close-up of Sofa: drawn separately at a larger scale so the
# keychain never enlarges a small sprite. 86 x 78 pixels.
def closeup_hair_back():
    """Long loose hair behind the head and shoulders, 96 x 124."""
    import math
    c = Canvas(96, 124)
    cx = 48
    c.ellipse(cx, 44, 36, 37, "gold")
    for y in range(44, 122):
        k = (y - 44) / 78
        half = 36 + 8 * k + 1.6 * math.sin(y / 5.0)
        for x in range(int(cx - half), int(cx + half) + 1):
            c.set(x, y, "gold")
    # Wavy strands.
    for x0 in range(cx - 40, cx + 41, 7):
        for y in range(50, 120):
            x = int(x0 + 2 * math.sin(y / 6.0 + x0))
            if c.get(x, y):
                c.set(x, y, "gold_d")
    # The ends of the hair, softly uneven.
    for x in range(96):
        cut = 112 + int(4 * math.sin(x / 4.0) + 3 * math.sin(x / 9.0))
        for y in range(cut, 124):
            c.set(x, y, 0)
    c.outline()
    return c


def closeup_head():
    """Sofa's face for the prologue close-up, 96 x 124: face, side-swept bangs
    and the locks falling in front of her shoulders. Eyes, blush and mouth are
    drawn by the keychain so she can look around and smile."""
    import math
    c = Canvas(96, 124)
    cx = 48
    # A soft face with a small chin.
    c.ellipse(cx, 50, 24, 21, "skin")
    c.ellipse(cx, 58, 19.5, 18, "skin")
    for x in range(cx - 13, cx + 14):
        c.set(x, 75 - (1 if abs(x - cx) > 9 else 0), "skin_d")
    # Hair cap and side-swept bangs: longer on her left, a parting on the right.
    for x in range(cx - 30, cx + 31):
        t = (x - (cx - 30)) / 60
        edge = 30 + int(round(9 * (1 - t) + 2 * math.sin(math.pi * ((x - cx + 30) % 15) / 15)))
        for y in range(6, edge + 1):
            if ((x - cx) / 37) ** 2 + ((y - 44) / 37) ** 2 <= 1:
                c.set(x, y, "gold")
        c.set(x, edge, "gold_d")
    # Locks along the cheeks and over the shoulders, gently waving.
    for side in (-1, 1):
        for y in range(34, 116):
            wave = 1.5 * math.sin(y / 6.0 + side)
            inner = 21.5 if y < 60 else 19 + (y - 60) * 0.25
            width = 7 if y < 96 else 7 - (y - 96) * 0.3
            for k in range(int(max(width, 1))):
                x = int(cx + side * (inner + k) + wave)
                c.set(x, y, "gold_d" if k == 0 or (y + k) % 9 == 0 else "gold")
    # Shine on the crown.
    for (x0, y0, n) in [(cx - 20, 14, 10), (cx - 5, 9, 9), (cx + 12, 13, 7)]:
        for k in range(n):
            c.set(x0 + k, y0 + (k * k) // 20, "gold_l")
            c.set(x0 + k, y0 + 1 + (k * k) // 20, "gold_l")
    # A few strands in the bangs.
    for (x0, y0, l) in [(cx - 18, 20, 13), (cx - 4, 17, 13), (cx + 16, 18, 9)]:
        for k in range(l):
            c.set(x0 + k // 4, y0 + k, "gold_d")
    # Eyebrows and a tiny nose.
    for side in (-1, 1):
        for k in range(6):
            c.set(cx + side * (7 + k), 43 - (1 if 1 <= k <= 3 else 0), "gold_d")
    c.set(cx, 60, "skin_d")
    c.set(cx + 1, 61, "skin_d")
    c.outline()
    return c


def closeup_body():
    c = Canvas(96, 36)
    c.ellipse(48, 40, 46, 30, "pink")
    c.ellipse(48, 42, 44, 24, "pink")
    c.rect(42, 0, 54, 10, "skin")
    c.ellipse(48, 9, 10, 4, "skin_d")
    c.ascii(42, 18, [".KK.KK.", "KRRKRRK", "KRRRRRK", ".KRRRK.", "..KRK.."], {"K": "ink", "R": "heart"})
    for x in range(8, 90, 9):
        c.vline(x, 26, 35, "pink_d")
    c.outline()
    return c


def closeup_hand(kind):
    """Hands for the close-up, in the same pixel size as the face."""
    c = Canvas(28, 34)
    if kind == "fingers":
        # Four fingertips gripping the bottom edge of the glass.
        c = Canvas(22, 10)
        for i in range(4):
            x = 1 + i * 5
            c.rect(x, 1, x + 3, 9, "skin")
            c.rect(x + 1, 1, x + 2, 2, "skin_d")
        c.outline()
        return c
    if kind == "palm":
        c.ellipse(13, 22, 9, 8, "skin")
        for i, (x, top) in enumerate(((6, 6), (10, 3), (14, 2), (18, 4))):
            c.rect(x, top, x + 2, 20, "skin")
            c.set(x + 1, top, "skin_d")
        c.rect(21, 14, 24, 17, "skin")
        c.rect(22, 12, 25, 15, "skin")
        c.rect(8, 29, 18, 33, "pink")
        c.hline(8, 18, 29, "pink_d")
    else:  # a soft fist, knuckles to the glass
        c.ellipse(13, 20, 9, 9, "skin")
        for i, x in enumerate((6, 10, 14, 18)):
            c.ellipse(x + 1, 12, 2, 2, "skin")
            c.set(x + 1, 15, "skin_d")
        c.rect(5, 20, 9, 23, "skin_d")
        c.rect(8, 29, 18, 33, "pink")
        c.hline(8, 18, 29, "pink_d")
    c.outline()
    return c


CLOSEUP = {"cu_head": closeup_head(), "cu_hair_back": closeup_hair_back(), "cu_body": closeup_body(),
           "cu_fingers": closeup_hand("fingers"), "cu_palm": closeup_hand("palm"),
           "cu_fist": closeup_hand("fist")}


# --------------------------------------------------------------------------
# The prologue's note with Igor's signature is real text drawn by the device;
# here only the paper and a wax heart.
def note_card():
    c = Canvas(96, 34)
    c.box(0, 0, 95, 33, "note", "ink")
    c.hline(1, 94, 1, "white")
    c.ascii(10, 25, [".K.K.", "KRKRK", ".KRK.", "..K.."], {"K": "ink", "R": "heart"})
    return c


EXTRA = {"note_card": note_card()}


def occluders():
    """Furniture in front of the heroes, drawn again over them (desk, table)."""
    out = {}
    d = Canvas(W, H)
    d.box(10, 112, 44, 117, "wood", "ink")
    d.hline(11, 43, 113, "wood_l")
    d.box(12, 117, 15, 134, "wood_d", "ink")
    d.box(39, 117, 42, 134, "wood_d", "ink")
    out["occ_desk"] = d.crop()
    t = Canvas(W, H)
    t.box(48, 104, 106, 110, "wood", "ink")
    t.hline(49, 105, 105, "wood_l")
    for x in (52, 101):
        t.box(x, 110, x + 3, 128, "wood_d", "ink")
    out["occ_table"] = t.crop()
    st = Canvas(W, H)
    st.box(132, 100, 146, 104, "wood", "ink")
    st.box(137, 104, 141, 120, "wood_d", "ink")
    out["occ_side_table"] = st.crop()
    return out


OCC = occluders()
for _k, (_c, _x, _y) in OCC.items():
    EXTRA[_k] = _c


def hero_parts():
    parts = {}
    for who, keys, pj in (("sofa", SOFA, PJ_KEYS_S), ("igor", IGOR, PJ_KEYS_I)):
        up = who.upper()
        g = globals()
        parts[f"{who}_head_front"] = sprite(g[f"{up}_HEAD_FRONT"], keys)
        parts[f"{who}_head_side"] = sprite(g[f"{up}_HEAD_SIDE"], keys)
        parts[f"{who}_head_back"] = sprite(g[f"{up}_HEAD_BACK"], keys)
        parts[f"{who}_torso_front"] = sprite(g[f"{up}_TORSO_FRONT"], keys)
        parts[f"{who}_torso_side"] = sprite(g[f"{up}_TORSO_SIDE"], keys)
        parts[f"{who}_torso_back"] = sprite(g[f"{up}_TORSO_BACK"], keys)
        parts[f"{who}_pj_front"] = sprite(g[f"{up}_TORSO_FRONT"], pj)
        parts[f"{who}_pj_side"] = sprite(g[f"{up}_TORSO_SIDE"], pj)
    parts["sofa_hair_front"] = sprite(SOFA_HAIR_FRONT, SOFA)
    parts["sofa_hair_side"] = sprite(SOFA_HAIR_SIDE, SOFA)
    parts["sofa_hair_back"] = sprite(SOFA_HAIR_BACK, SOFA)
    return parts


HERO = hero_parts()


# --------------------------------------------------------------------------
def c_ident(name):
    return name.replace("-", "_")


def season_sprites():
    """The New Year tree: three tiers, a star, ornaments and lights that blink
    (two frames with the light colours swapped)."""
    keys = dict(PROP_KEYS, **{"1": "plant_d", "2": "plant", "3": "plant_l", "4": "garland", "5": "garland2",
                              "6": "gold", "7": "wood_d", "8": "heart"})
    W, H, cx = 17, 27, 8
    tiers = [(3, 9, 1, 4), (8, 16, 2, 6), (14, 23, 3, 8)]
    ornaments = {(cx - 3, 12): "8", (cx + 2, 9): "6", (cx + 4, 18): "8", (cx - 5, 19): "6", (cx + 1, 15): "8",
                 (cx - 1, 21): "8", (cx + 5, 21): "6", (cx - 2, 6): "8"}
    out = {}
    for name, flip in (("xmas_tree_a", False), ("xmas_tree_b", True)):
        rows = [["."] * W for _ in range(H)]
        for y in range(H):
            hw = -1
            for top, bottom, w0, w1 in tiers:
                if top <= y <= bottom:
                    hw = max(hw, w0 + (w1 - w0) * (y - top) // max(1, bottom - top))
            if hw < 0:
                continue
            for dx in range(-hw, hw + 1):
                x = cx + dx
                if abs(dx) == hw or y == tiers[-1][1]:
                    ch = "K"
                elif dx < -hw // 3:
                    ch = "1"
                elif dx > hw // 3:
                    ch = "3"
                else:
                    ch = "2"
                if ch != "K" and (y + dx) % 5 == 0 and y > 4:
                    ch = "4" if ((dx + y) // 5 % 2 == 0) != flip else "5"
                if ch != "K" and (x, y) in ornaments:
                    ch = ornaments[(x, y)]
                rows[y][x] = ch
        # The star and the trunk.
        for x, y, ch in ((cx, 0, "6"), (cx - 1, 1, "6"), (cx, 1, "6"), (cx + 1, 1, "6"), (cx, 2, "6")):
            rows[y][x] = ch
        for y in (24, 25):
            rows[y][cx - 2] = rows[y][cx + 2] = "K"
            for x in range(cx - 1, cx + 2):
                rows[y][x] = "7"
        for x in range(cx - 2, cx + 3):
            rows[26][x] = "K"
        out[name] = sprite(["".join(r) for r in rows], keys)
    return out


SEASON = season_sprites()


def write_c():
    sprites = {}
    for table in (HERO, {k: sprite(v, PROP_KEYS) for k, v in PROPS.items()}, BIG_PROPS, CLOSEUP, EXTRA, SEASON):
        for k, v in table.items():
            sprites[k] = v
    names = list(sprites)
    h = ["/* Generated by firmware/tools/home/make_home_art.py. Do not edit. */",
         "#pragma once", "#include <stdint.h>", "", "#ifdef __cplusplus", 'extern "C" {', "#endif", "",
         "typedef struct { uint8_t w, h; const uint8_t *px; } home_sprite_t;", "",
         f"#define HOME_PALETTE_SIZE {len(PALETTE)}",
         "extern const uint32_t home_palette_rgb[HOME_PALETTE_SIZE];",
         "extern const uint8_t home_palette_class[HOME_PALETTE_SIZE];",
         "extern const uint8_t home_shade[HOME_PALETTE_SIZE];  /* a darker twin, for shadows */",
         "", f"#define HOME_W {W}", f"#define HOME_H {H}", f"#define HOME_FLOOR_Y {FLOOR_Y}",
         "extern const uint8_t home_room_kitchen[HOME_W * HOME_H];",
         "extern const uint8_t home_room_hall[HOME_W * HOME_H];",
         "extern const uint8_t home_room_bath[HOME_W * HOME_H];", ""] + \
        [f"#define HOME_{k.upper()}_X {x}\n#define HOME_{k.upper()}_Y {y}" for k, (_, x, y) in OCC.items()] + ["",
         "enum {"]
    for i, (name, _, _) in enumerate(PALETTE):
        h.append(f"    HC_{name.upper()} = {i},")
    h.append("};")
    h.append("")
    h.append("enum home_sprite_id {")
    for i, n in enumerate(names):
        h.append(f"    HS_{c_ident(n).upper()} = {i},")
    h.append(f"    HS_COUNT = {len(names)}")
    h.append("};")
    h.append("extern const home_sprite_t home_sprites[HS_COUNT];")
    h += ["", "#ifdef __cplusplus", "}", "#endif", ""]
    (APP / "home_art.h").write_text("\n".join(h))

    def arr(name, data, per=32):
        lines = [f"const uint8_t {name}[] = {{"] if not name.startswith("static") else [f"{name}[] = {{"]
        for i in range(0, len(data), per):
            lines.append("    " + ",".join(str(v) for v in data[i:i + per]) + ",")
        lines.append("};")
        return lines

    shade = []
    for i, (_, rgb, cls) in enumerate(PALETTE):
        if i == 0:
            shade.append(0)
            continue
        r, g, b = rgb >> 16, (rgb >> 8) & 255, rgb & 255
        target = (r * 0.68, g * 0.62, b * 0.7)
        best, bd = i, 1e9
        for j, (_, rgb2, cls2) in enumerate(PALETTE):
            if j == 0 or cls2 != NORMAL:
                continue
            r2, g2, b2 = rgb2 >> 16, (rgb2 >> 8) & 255, rgb2 & 255
            d = (r2 - target[0]) ** 2 + (g2 - target[1]) ** 2 + (b2 - target[2]) ** 2
            if d < bd and r2 + g2 + b2 < r + g + b:
                best, bd = j, d
        shade.append(best)

    c = ["/* Generated by firmware/tools/home/make_home_art.py. Do not edit. */", '#include "home_art.h"', ""]
    c.append("const uint32_t home_palette_rgb[HOME_PALETTE_SIZE] = {")
    c += [f"    0x{rgb:06X},  /* {name} */" for name, rgb, _ in PALETTE]
    c.append("};")
    c.append("const uint8_t home_palette_class[HOME_PALETTE_SIZE] = {" +
             ",".join(str(cls) for _, _, cls in PALETTE) + "};")
    c.append("const uint8_t home_shade[HOME_PALETTE_SIZE] = {" + ",".join(map(str, shade)) + "};")
    c.append("")
    for name, room in ROOMS.items():
        c += arr(f"home_room_{name}", [v for row in room.px for v in row])
    for n in names:
        s = sprites[n]
        assert s.w < 256 and s.h < 256, n
        c += arr(f"static const uint8_t px_{c_ident(n)}", [v for row in s.px for v in row])
    c.append("")
    c.append("const home_sprite_t home_sprites[HS_COUNT] = {")
    for n in names:
        s = sprites[n]
        c.append(f"    {{{s.w}, {s.h}, px_{c_ident(n)}}},")
    c.append("};")
    (APP / "home_art.c").write_text("\n".join(c) + "\n")
    return sprites


def preview(sprites):
    from PIL import Image
    OUT.mkdir(exist_ok=True)
    pal = [(rgb >> 16, (rgb >> 8) & 255, rgb & 255) for _, rgb, _ in PALETTE]

    def img(cv, scale=4, bg=(40, 36, 44)):
        im = Image.new("RGB", (cv.w, cv.h), bg)
        for y in range(cv.h):
            for x in range(cv.w):
                if cv.px[y][x]:
                    im.putpixel((x, y), pal[cv.px[y][x]])
        return im.resize((cv.w * scale, cv.h * scale), Image.NEAREST)

    for name, room in ROOMS.items():
        img(room, 3).save(OUT / f"room_{name}.png")
    sheet_w = 1400
    x = y = 8
    row_h = 0
    tiles = []
    for n in sprites:
        im = img(sprites[n], 4)
        if x + im.width > sheet_w:
            x = 8
            y += row_h + 8
            row_h = 0
        tiles.append((im, x, y))
        x += im.width + 8
        row_h = max(row_h, im.height)
    sheet = Image.new("RGB", (sheet_w, y + row_h + 8), (24, 22, 28))
    for im, x, y in tiles:
        sheet.paste(im, (x, y))
    sheet.save(OUT / "sprites.png")


if __name__ == "__main__":
    sp = write_c()
    preview(sp)
    print(f"{len(PALETTE)} colours, {len(sp)} sprites, rooms: {', '.join(ROOMS)}")
