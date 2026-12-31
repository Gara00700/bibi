"""The couple's shared wallet and the flat's shop.

One wallet per couple. Coins come from things the two do together (a meeting
nearby, a yes to an invitation, a surprise opened, a look at the keychain each
day), each with a daily limit. A purchase carries an operation id chosen by the
keychain: the same id never spends twice, even after a timeout and a retry, and
two purchases at once cannot spend the last coins twice.

Item numbers are stored: add new ones at the end, never renumber.
The firmware uses the same ordered catalogue for the pixel-art previews.
"""

import time

FIRST_HOME = 30
REWARDS = {               # reason: (coins, most a day)
    "meet": (5, 20),
    "invite": (3, 15),
    "box": (2, 6),
    "daily": (2, 2),
}
# Each item has a slot, price, Russian name and mobile preview colour.
ITEMS = [
    (0, 15, "Мятные стены", "#5e8f84"),
    (0, 15, "Персиковые стены", "#c98b73"),
    (0, 15, "Стены ночное небо", "#3e4a7a"),
    (1, 15, "Лимонная кухня", "#c9b45e"),
    (1, 15, "Розовая кухня", "#c97e8e"),
    (1, 15, "Сливочная кухня", "#d9c7a6"),
    (2, 15, "Сиреневая плитка", "#c3b4e0"),
    (2, 15, "Мятная плитка", "#b2e3c8"),
    (2, 15, "Персиковая плитка", "#f2c9b0"),
    (3, 20, "Лавандовый свитер Софы", "#b79be0"),
    (3, 20, "Жёлтый свитер Софы", "#f6d365"),
    (3, 20, "Мятный свитер Софы", "#8fd6b4"),
    (4, 20, "Синий кардиган Игоря", "#5b83c9"),
    (4, 20, "Бордовый кардиган Игоря", "#a8465c"),
    (4, 20, "Горчичный кардиган Игоря", "#c99a3e"),
    (5, 40, "Одеяло-небо", "#7fa7d9"),
    (5, 40, "Розовое одеяло", "#f2a0b5"),
    (5, 40, "Мятное одеяло", "#8fd1b0"),
    (6, 30, "Синий диван", "#5f7fc4"),
    (6, 30, "Зелёный диван", "#5fa37a"),
    (7, 10, "Мятные кружки", "#8fd6b4"),
    (7, 10, "Жёлтые кружки", "#f6d365"),
    (6, 30, "Черничный диван", "#795c9d"),
    (5, 40, "Плед «Какао»", "#a96b53"),
    (1, 15, "Лавандовая кухня", "#aa90c8"),
    (2, 15, "Плитка «Море»", "#80c7d1"),
    (3, 20, "Свитер «Клубника»", "#ee819f"),
    (3, 20, "Свитер «Черника»", "#777edf"),
    (4, 20, "Кардиган «Лес»", "#3f7972"),
    (4, 20, "Кардиган «Космос»", "#554a81"),
    (3, 26, "Платье Вишня", "#b24369"),
    (3, 26, "Платье Сирень", "#ae8de0"),
    (8, 16, "Юбка Морская", "#3d79ad"),
    (8, 16, "Юбка Персик", "#d58166"),
    (8, 15, "Шорты Джинс", "#546fad"),
    (8, 15, "Шорты Мята", "#69ab96"),
    (10, 22, "Пижама Облака", "#90a7e5"),
    (10, 22, "Пижама Малинка", "#d87c9e"),
    (12, 10, "Бант Клубничка", "#ff547a"),
    (12, 12, "Серьги Жемчуг", "#f7e5cd"),
    (12, 12, "Кулон Сердце", "#ffbd73"),
    (4, 18, "Футболка Океан", "#548fb8"),
    (4, 18, "Футболка Кораллы", "#db7960"),
    (4, 18, "Футболка Молоко", "#e7d5bb"),
    (9, 15, "Шорты Графит", "#5b5f73"),
    (9, 15, "Шорты Песок", "#c4a174"),
    (11, 22, "Пижама Звёзды", "#606aa9"),
    (11, 22, "Пижама Сосны", "#598e7c"),
    (13, 12, "Очки Круглые", "#84533a"),
    (13, 10, "Значок Молния", "#f7c65d"),
]
LEGACY_SLOTS = 8
LEGACY_ITEMS = 30
SLOTS = 14
DRESSES = (30, 31)
SOFA_TOP = 3
SOFA_BOTTOM = 8


def initialize(db):
    db.executescript("""
        CREATE TABLE IF NOT EXISTS home_wallets (couple_id INTEGER PRIMARY KEY, coins INTEGER NOT NULL,
                                                 started INTEGER NOT NULL);
        CREATE TABLE IF NOT EXISTS home_operations (couple_id INTEGER NOT NULL, op TEXT NOT NULL,
                                                    reply TEXT NOT NULL, PRIMARY KEY(couple_id, op));
        CREATE TABLE IF NOT EXISTS home_rewards (couple_id INTEGER NOT NULL, day TEXT NOT NULL, reason TEXT NOT NULL,
                                                 coins INTEGER NOT NULL, PRIMARY KEY(couple_id, day, reason));
        CREATE TABLE IF NOT EXISTS home_owned (couple_id INTEGER NOT NULL, item INTEGER NOT NULL,
                                               PRIMARY KEY(couple_id, item));
        CREATE TABLE IF NOT EXISTS home_worn (couple_id INTEGER NOT NULL, slot INTEGER NOT NULL, item INTEGER NOT NULL,
                                              PRIMARY KEY(couple_id, slot));
    """)


def _wallet(db, couple_id):
    """The couple's coins; the first look at the flat brings the welcome coins."""
    row = db.execute("SELECT coins FROM home_wallets WHERE couple_id=?", (couple_id,)).fetchone()
    if row is None:
        db.execute("INSERT INTO home_wallets VALUES (?,?,?)", (couple_id, FIRST_HOME, int(time.time())))
        return FIRST_HOME
    return row[0]


def reward(db, couple_id, reason, day):
    """Adds the reason's coins unless today's limit for it is reached. Returns the coins added."""
    coins, most = REWARDS[reason]
    _wallet(db, couple_id)
    db.execute("INSERT OR IGNORE INTO home_rewards VALUES (?,?,?,0)", (couple_id, day, reason))
    got = db.execute("SELECT coins FROM home_rewards WHERE couple_id=? AND day=? AND reason=?",
                     (couple_id, day, reason)).fetchone()[0]
    add = min(coins, most - got)
    if add <= 0:
        return 0
    db.execute("UPDATE home_rewards SET coins=coins+? WHERE couple_id=? AND day=? AND reason=?",
               (add, couple_id, day, reason))
    db.execute("UPDATE home_wallets SET coins=coins+? WHERE couple_id=?", (add, couple_id))
    return add


def state(db, couple_id, day, wardrobe=False):
    """The day's look at the keychain counts once, in both protocol versions."""
    reward(db, couple_id, "daily", day)
    wallet = snapshot(db, couple_id)
    if wardrobe:
        return style_line(wallet)
    owned = " ".join(str(item) for item in wallet["owned"] if item < LEGACY_ITEMS) or "-"
    worn = legacy_worn(wallet["worn"])
    active = " ".join(f"{slot}:{item}" for slot, item in enumerate(worn) if item >= 0) or "-"
    return f"WALLET {wallet['coins']}\nOWN {owned}\nWORN {active}\n"


def worn_items(db, couple_id):
    worn = [-1] * SLOTS
    for slot, item in db.execute("SELECT slot, item FROM home_worn WHERE couple_id=?", (couple_id,)):
        worn[slot] = item
    return worn


def legacy_worn(worn):
    return [item if item < LEGACY_ITEMS else -1 for item in worn[:LEGACY_SLOTS]]


def snapshot(db, couple_id, start=True):
    coins = _wallet(db, couple_id) if start else db.execute(
        "SELECT COALESCE((SELECT coins FROM home_wallets WHERE couple_id=?), -1)", (couple_id,)).fetchone()[0]
    return {
        "coins": coins,
        "owned": [row[0] for row in db.execute(
            "SELECT item FROM home_owned WHERE couple_id=? ORDER BY item", (couple_id,))],
        "worn": worn_items(db, couple_id),
    }


def style_line(wallet):
    owned = sum(1 << item for item in wallet["owned"])
    worn = " ".join(map(str, wallet["worn"]))
    return f"STYLE {wallet['coins']} {owned:x} {worn}\n"


def catalogue():
    sofa, igor = (3, 8, 10, 12), (4, 9, 11, 13)
    return [{"id": item, "slot": slot, "price": price, "name": name, "color": color,
             "hero": 0 if slot in sofa else 1 if slot in igor else None}
            for item, (slot, price, name, color) in enumerate(ITEMS)]


def _equip(db, couple_id, item):
    slot = ITEMS[item][0]
    if item in DRESSES:
        db.execute("DELETE FROM home_worn WHERE couple_id=? AND slot=?", (couple_id, SOFA_BOTTOM))
    elif slot == SOFA_BOTTOM:
        db.execute("DELETE FROM home_worn WHERE couple_id=? AND slot=? AND item IN (?,?)",
                   (couple_id, SOFA_TOP, *DRESSES))
    db.execute("INSERT OR REPLACE INTO home_worn VALUES (?,?,?)", (couple_id, slot, item))


def buy(db, couple_id, item, op):
    """POST pet/buy/<item>/<op>: BOUGHT <coins left>, POOR <coins>, OWNED, or the
    first answer again for an operation id seen before."""
    if not 0 <= item < len(ITEMS):
        return None
    done = db.execute("SELECT reply FROM home_operations WHERE couple_id=? AND op=?", (couple_id, op)).fetchone()
    if done:
        return done[0]
    db.execute("BEGIN IMMEDIATE")
    try:
        # The same operation may have finished on another thread meanwhile.
        done = db.execute("SELECT reply FROM home_operations WHERE couple_id=? AND op=?", (couple_id, op)).fetchone()
        if done:
            db.execute("COMMIT")
            return done[0]
        coins = _wallet(db, couple_id)
        if db.execute("SELECT 1 FROM home_owned WHERE couple_id=? AND item=?", (couple_id, item)).fetchone():
            reply = "OWNED\n"
        elif coins < ITEMS[item][1]:
            reply = f"POOR {coins}\n"
        else:
            db.execute("UPDATE home_wallets SET coins=coins-? WHERE couple_id=? AND coins>=?",
                       (ITEMS[item][1], couple_id, ITEMS[item][1]))
            db.execute("INSERT INTO home_owned VALUES (?,?)", (couple_id, item))
            # A new thing is put on at once.
            _equip(db, couple_id, item)
            reply = f"BOUGHT {coins - ITEMS[item][1]}\n"
        db.execute("INSERT INTO home_operations VALUES (?,?,?)", (couple_id, op, reply))
        db.execute("COMMIT")
    except Exception:
        db.execute("ROLLBACK")
        raise
    return reply


def wear(db, couple_id, item, slot=None, expected=None):
    """POST pet/wear/<item> puts on an owned item; pet/wear/off/<slot> takes the slot back to the start."""
    if slot is not None:
        if not 0 <= slot < SLOTS:
            return None
        db.execute("DELETE FROM home_worn WHERE couple_id=? AND slot=? AND (? IS NULL OR item=?)",
                   (couple_id, slot, expected, expected))
        return "OK\n"
    if not 0 <= item < len(ITEMS):
        return None
    db.execute("BEGIN IMMEDIATE")
    try:
        owned = db.execute("SELECT 1 FROM home_owned WHERE couple_id=? AND item=?", (couple_id, item)).fetchone()
        if owned:
            _equip(db, couple_id, item)
        db.execute("COMMIT")
    except Exception:
        db.execute("ROLLBACK")
        raise
    return "OK\n" if owned else "NOT_OWNED\n"
