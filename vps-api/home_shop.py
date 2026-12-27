"""The couple's shared wallet and the flat's shop.

One wallet per couple. Coins come from things the two do together (a meeting
nearby, a yes to an invitation, a surprise opened, a look at the keychain each
day), each with a daily limit. A purchase carries an operation id chosen by the
keychain: the same id never spends twice, even after a timeout and a retry, and
two purchases at once cannot spend the last coins twice.

Items only recolour the flat (keychain: home_shop.h), so the catalogue here is
numbers and prices; the keychain knows what each one looks like. Item numbers
are stored: add new ones at the end, never renumber.
"""

import time

FIRST_HOME = 30
REWARDS = {               # reason: (coins, most a day)
    "meet": (5, 20),
    "invite": (3, 15),
    "box": (2, 6),
    "daily": (2, 2),
}
# item: (slot, price). Slots: 0 hall walls, 1 kitchen walls, 2 bathroom tiles,
# 3 Sofa's sweater, 4 Igor's cardigan, 5 the blanket, 6 the sofa, 7 the mugs.
ITEMS = [
    (0, 15), (0, 15), (0, 15),
    (1, 15), (1, 15), (1, 15),
    (2, 15), (2, 15), (2, 15),
    (3, 20), (3, 20), (3, 20),
    (4, 20), (4, 20), (4, 20),
    (5, 40), (5, 40), (5, 40),
    (6, 30), (6, 30),
    (7, 10), (7, 10),
]
SLOTS = 8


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


def state(db, couple_id, day):
    """GET pet/home for the keychain: WALLET <coins>, OWN <items...>, WORN <slot>:<item>...
    The day's look at the keychain counts once."""
    reward(db, couple_id, "daily", day)
    coins = _wallet(db, couple_id)
    owned = [r[0] for r in db.execute("SELECT item FROM home_owned WHERE couple_id=? ORDER BY item", (couple_id,))]
    worn = [f"{s}:{i}" for s, i in db.execute("SELECT slot, item FROM home_worn WHERE couple_id=? ORDER BY slot",
                                              (couple_id,))]
    return f"WALLET {coins}\nOWN {' '.join(map(str, owned)) or '-'}\nWORN {' '.join(worn) or '-'}\n"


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
            db.execute("INSERT OR REPLACE INTO home_worn VALUES (?,?,?)", (couple_id, ITEMS[item][0], item))
            reply = f"BOUGHT {coins - ITEMS[item][1]}\n"
        db.execute("INSERT INTO home_operations VALUES (?,?,?)", (couple_id, op, reply))
        db.execute("COMMIT")
    except Exception:
        db.execute("ROLLBACK")
        raise
    return reply


def wear(db, couple_id, item, slot=None):
    """POST pet/wear/<item> puts on an owned item; pet/wear/off/<slot> takes the slot back to the start."""
    if slot is not None:
        if not 0 <= slot < SLOTS:
            return None
        db.execute("DELETE FROM home_worn WHERE couple_id=? AND slot=?", (couple_id, slot))
        return "OK\n"
    if not 0 <= item < len(ITEMS):
        return None
    if not db.execute("SELECT 1 FROM home_owned WHERE couple_id=? AND item=?", (couple_id, item)).fetchone():
        return "NOT_OWNED\n"
    db.execute("INSERT OR REPLACE INTO home_worn VALUES (?,?,?)", (couple_id, ITEMS[item][0], item))
    return "OK\n"
