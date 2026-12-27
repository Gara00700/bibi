"""Things the two of a couple send each other through their keychains and the
web app: «думаю о тебе» (wave), moods, the heart screen (holding hands and taps
in rhythm), the day's «Рядом» keys and meetings, and the notifications the
keychains pick up with the album (the PET line).

The tables keep their old pet_* names: renaming them would need a migration of
the live database. The tables of the removed pets stay untouched and unused.
"""

import hashlib
import hmac
import secrets
import time

import hero_lines
import home_shop

MOODS = 8                   # together.h: mood_count; 1..8, 0 clears
MOOD_FRESH = 12 * 3600      # a mood shows for twelve hours
HAND_FRESH = 3.5            # seconds a "holding" report lasts
TAP_FRESH = 10              # seconds a batch of heart taps is still played to the partner
TAP_GAP_MAX = 3000          # ms between two taps in a batch
TAP_BATCH = 8
HAND_TELL_EVERY = 30        # the partner is called to the heart at most this often
WAVE_EVERY = 120            # seconds between two "I miss you" waves of one keychain
MEET_EVERY = 3 * 3600       # a meeting nearby counts once per three hours


RING = (0, 1, 2, 3, 4, 5, 8, 9)   # home_life.h: ring_order (8 tickle, 9 heart since build 24)
INVITES = 3                 # 1 «Прилипнуть» (a hug), 2 «Гулять?» 15 minutes, 3 «Чай и созвон»
INVITE_TTL = 30 * 60        # an unanswered invitation fades; it never becomes a yes
ANSWERS = 2                 # 1 yes, 2 later
COMMAND_EVERY = 4           # seconds between two commands of one keychain


def initialize(db):
    hero_lines.initialize(db)
    db.executescript("""
        CREATE TABLE IF NOT EXISTS pet_events (
            id INTEGER PRIMARY KEY AUTOINCREMENT, device TEXT NOT NULL, kind TEXT NOT NULL,
            arg INTEGER NOT NULL DEFAULT 0
        );
        CREATE INDEX IF NOT EXISTS pet_events_by_device ON pet_events(device, id);
        CREATE TABLE IF NOT EXISTS pet_waves (device TEXT PRIMARY KEY, at INTEGER NOT NULL);
        CREATE TABLE IF NOT EXISTS pet_hands (device TEXT PRIMARY KEY, holding INTEGER NOT NULL, at REAL NOT NULL,
                                              told REAL);
        CREATE TABLE IF NOT EXISTS pet_taps (device TEXT PRIMARY KEY, seq INTEGER NOT NULL, gaps TEXT NOT NULL,
                                             at REAL NOT NULL, told REAL);
        CREATE TABLE IF NOT EXISTS pet_moods (person TEXT PRIMARY KEY, mood INTEGER NOT NULL, at INTEGER NOT NULL);
        CREATE TABLE IF NOT EXISTS pet_near (couple_id INTEGER PRIMARY KEY, secret BLOB NOT NULL,
                                             met_at INTEGER NOT NULL DEFAULT 0);
        CREATE TABLE IF NOT EXISTS pet_meets (device TEXT PRIMARY KEY, at INTEGER NOT NULL);
        CREATE TABLE IF NOT EXISTS hero_commands (device TEXT PRIMARY KEY, at REAL NOT NULL);
        CREATE TABLE IF NOT EXISTS hero_invites (
            id INTEGER PRIMARY KEY AUTOINCREMENT, couple_id INTEGER NOT NULL, sender TEXT NOT NULL,
            kind INTEGER NOT NULL, at INTEGER NOT NULL, answer INTEGER NOT NULL DEFAULT 0
        );
        CREATE TABLE IF NOT EXISTS hero_boxes (
            id INTEGER PRIMARY KEY AUTOINCREMENT, couple_id INTEGER NOT NULL, sender TEXT NOT NULL,
            at INTEGER NOT NULL, opened INTEGER NOT NULL DEFAULT 0
        );
    """)


def _partners(db, couple_id, code):
    return [row[0] for row in db.execute(
        "SELECT code FROM devices WHERE couple_id=? AND code<>? ORDER BY code", (couple_id, code))]


def _notify(db, devices, kind, arg=0):
    for device in devices:
        db.execute("INSERT INTO pet_events(device,kind,arg) VALUES (?,?,?)", (device, kind, arg))


def status_line(db, couple_id, code):
    """PET 0 -1 -1 -1 0 0 0 <event id> <event kind> <event arg>.

    The first seven fields described the pets; they stay in place with neutral
    values so keychains with older firmware still read the line."""
    pending = db.execute("SELECT id,kind,arg FROM pet_events WHERE device=? ORDER BY id LIMIT 1",
                         (code,)).fetchone()
    event = f'{pending["id"]} {pending["kind"]} {pending["arg"]}' if pending else "0 none 0"
    return f"PET 0 -1 -1 -1 0 0 0 {event}\n"


def seen(db, code, event_id):
    db.execute("DELETE FROM pet_events WHERE device=? AND id<=?", (code, event_id))


def wave(db, couple_id, code):
    """"I miss you" from the pet of this keychain to the partner's."""
    partners = _partners(db, couple_id, code)
    if not partners:
        return "NO no_partner\n"
    now = int(time.time())
    last = db.execute("SELECT at FROM pet_waves WHERE device=?", (code,)).fetchone()
    if last and now - last[0] < WAVE_EVERY:
        return f"WAIT {WAVE_EVERY - (now - last[0])}\n"
    db.execute("INSERT OR REPLACE INTO pet_waves VALUES (?,?)", (code, now))
    _notify(db, partners, "wave")
    return "OK\n"


def _near_secret(db, couple_id):
    db.execute("INSERT OR IGNORE INTO pet_near(couple_id, secret) VALUES (?,?)",
               (couple_id, secrets.token_bytes(16)))
    return db.execute("SELECT secret FROM pet_near WHERE couple_id=?", (couple_id,)).fetchone()[0]


def near_token(secret, device, day):
    """Six bytes a keychain sends over Bluetooth on this Moscow day. Only its
    partner knows them, and they change every day, so strangers can neither
    recognise nor follow a keychain."""
    return hmac.new(secret, f"{device}/{day}".encode(), hashlib.sha256).hexdigest()[:12]


def near(db, couple_id, code, day):
    """NEAR <token of this keychain> <token of the partner's>."""
    partners = _partners(db, couple_id, code)
    if not partners:
        return "NO no_partner\n"
    secret = _near_secret(db, couple_id)
    return f"NEAR {near_token(secret, code, day)} {near_token(secret, partners[0], day)}\n"


def meet(db, couple_id, code, day=None):
    """Both keychains saw each other over Bluetooth: MET 0 once in three hours
    per keychain, otherwise WAIT <seconds>."""
    partners = _partners(db, couple_id, code)
    if not partners:
        return "NO no_partner\n"
    now = int(time.time())
    last = db.execute("SELECT at FROM pet_meets WHERE device=?", (code,)).fetchone()
    if last and now - last[0] < MEET_EVERY:
        return f"WAIT {MEET_EVERY - (now - last[0])}\n"
    db.execute("INSERT OR REPLACE INTO pet_meets VALUES (?,?)", (code, now))
    _near_secret(db, couple_id)
    db.execute("UPDATE pet_near SET met_at=? WHERE couple_id=?", (now, couple_id))
    if day:
        home_shop.reward(db, couple_id, "meet", day)
    return "MET 0\n"


# ----------------------------------------------------------- the web app

def web_moods(db, user_id, partner_id=None):
    return {"me": _mood(db, f"u{user_id}"), "partner": _mood(db, f"u{partner_id}") if partner_id else None}


def web_wave(db, couple_id, user_id):
    """"I miss you" from the web app to the keychains of the partner.
    Returns None when sent, else the reason: no_partner or the seconds to wait."""
    devices = [code for code, holder in db.execute(
        "SELECT code, holder FROM devices WHERE couple_id=? ORDER BY code", (couple_id,)) if holder != user_id]
    if not devices:
        return "no_partner"
    key, now = f"user:{user_id}", int(time.time())
    last = db.execute("SELECT at FROM pet_waves WHERE device=?", (key,)).fetchone()
    if last and now - last[0] < WAVE_EVERY:
        return WAVE_EVERY - (now - last[0])
    db.execute("INSERT OR REPLACE INTO pet_waves VALUES (?,?)", (key, now))
    _notify(db, devices, "wave")
    return None


# ------------------------------------------------- moods and the heart screen

def _person(db, code):
    """Who carries a keychain, for moods: the account, or the keychain itself."""
    row = db.execute("SELECT holder FROM devices WHERE code=?", (code,)).fetchone()
    return f"u{row[0]}" if row and row[0] is not None else f"d{code}"


def _mood(db, person):
    row = db.execute("SELECT mood, at FROM pet_moods WHERE person=?", (person,)).fetchone()
    if not row or not row["mood"] or time.time() - row["at"] > MOOD_FRESH:
        return None
    return {"mood": row["mood"], "at": row["at"]}


def _set_mood(db, person, mood, partners):
    db.execute("INSERT OR REPLACE INTO pet_moods VALUES (?,?,?)", (person, mood, int(time.time())))
    if mood:
        _notify(db, partners, "mood", mood)


def mood(db, couple_id, code, value):
    """How the keychain's person feels; the partner's keychains show it."""
    partners = _partners(db, couple_id, code)
    if not partners:
        return "NO no_partner\n"
    _set_mood(db, _person(db, code), value, partners)
    return "OK\n"


def web_mood(db, couple_id, user_id, value):
    devices = [code for code, holder in db.execute(
        "SELECT code, holder FROM devices WHERE couple_id=? ORDER BY code", (couple_id,)) if holder != user_id]
    _set_mood(db, f"u{user_id}", value, devices)
    return None if devices else "no_partner"


def hand(db, couple_id, code, holding, seq=None, gaps=()):
    """A finger on the heart of this keychain (or not). Replies HAND <1 while the
    partner holds too>. The first hold calls the partner's keychain.

    Taps on the heart come as a batch: a running number and the gaps between the
    taps in ms. The reply then adds the partner's latest fresh batch,
    HAND <theirs> <seq> <gap> <gap> ..., so their keychain beats in the same
    rhythm. Old firmware reads only the first number."""
    now = time.time()
    partners = _partners(db, couple_id, code)
    row = db.execute("SELECT told FROM pet_hands WHERE device=?", (code,)).fetchone()
    told = row["told"] if row else None
    db.execute("INSERT OR REPLACE INTO pet_hands VALUES (?,?,?,?)", (code, int(holding), now, told))
    theirs = any(r["holding"] and now - r["at"] < HAND_FRESH for r in db.execute(
        f"SELECT holding, at FROM pet_hands WHERE device IN ({','.join('?' * len(partners))})", partners)) \
        if partners else False
    if holding and not theirs and partners and (told is None or now - told > HAND_TELL_EVERY):
        _notify(db, partners, "hand")
        db.execute("UPDATE pet_hands SET told=? WHERE device=?", (now, code))
    if not holding and partners:
        # Let go: the call to hold hands is over.
        db.execute(f"DELETE FROM pet_events WHERE kind='hand' AND device IN ({','.join('?' * len(partners))})",
                   partners)
    if seq is not None and gaps and partners:
        row = db.execute("SELECT told FROM pet_taps WHERE device=?", (code,)).fetchone()
        tap_told = row["told"] if row else None
        db.execute("INSERT OR REPLACE INTO pet_taps VALUES (?,?,?,?,?)",
                   (code, seq, " ".join(map(str, gaps)), now, tap_told))
        # Call the partner's keychain if it is not on the heart screen already.
        watching = any(now - r["at"] < HAND_FRESH for r in db.execute(
            f"SELECT at FROM pet_hands WHERE device IN ({','.join('?' * len(partners))})", partners))
        if not watching and (tap_told is None or now - tap_told > HAND_TELL_EVERY):
            _notify(db, partners, "tap")
            db.execute("UPDATE pet_taps SET told=? WHERE device=?", (now, code))
    taps = ""
    if partners:
        row = db.execute(f"SELECT seq, gaps, at FROM pet_taps WHERE device IN ({','.join('?' * len(partners))}) "
                         "ORDER BY at DESC LIMIT 1", partners).fetchone()
        if row and now - row["at"] < TAP_FRESH:
            taps = f" {row['seq']} {row['gaps']}"
    return f"HAND {int(theirs)}{taps}\n"


# ------------------------------------------------------- commands to the heroes

def command(db, couple_id, code, value, hour, day, ask_api=None):
    """One of you told their hero to do something (value = command * 2 + hero,
    hero 0 Sofa, 1 Igor). The partner's keychain plays the same scene; the
    reply carries the hero's line: CMD <hex of UTF-8>, or CMD - for the
    keychain's own line. WAIT <seconds> when sent too often."""
    now = time.time()
    last = db.execute("SELECT at FROM hero_commands WHERE device=?", (code,)).fetchone()
    if last and now - last[0] < COMMAND_EVERY:
        return f"WAIT {int(COMMAND_EVERY - (now - last[0])) + 1}\n"
    db.execute("INSERT OR REPLACE INTO hero_commands VALUES (?,?)", (code, now))
    _notify(db, _partners(db, couple_id, code), "cmd", value)
    line = None
    if hero_lines._allowed_today(db, couple_id, day):
        line = hero_lines.ask(value // 2, value % 2, hour, ask_api)
    return f"CMD {line.encode().hex() if line else '-'}\n"


def lines(db, couple_id, day, ask_api=None):
    """GET pet/lines: the day's lines for the heroes, LINE <command> <hero>
    <hex of UTF-8> each, or NONE."""
    pack = hero_lines.day_pack(db, couple_id, day, ask_api)
    if not pack:
        return "NONE\n"
    return "".join(f"LINE {command} {hero} {line.encode().hex()}\n" for command, hero, line in pack)


# ------------------------------------------------ invitations and surprises
# The sender is a keychain code or "user:<id>" for the web app. Each side's
# keychains are told with an event: inv <kind> to the invited, ans <kind*4 +
# answer> back to the sender, box 0 for a surprise, opened 0 when it is opened.

def _devices_of_others(db, couple_id, sender):
    """Keychains of the other person: not the sender's, not held by the sender."""
    if sender.startswith("user:"):
        user = int(sender[5:])
        return [code for code, holder in db.execute(
            "SELECT code, holder FROM devices WHERE couple_id=? ORDER BY code", (couple_id,)) if holder != user]
    return _partners(db, couple_id, sender)


def _devices_of(db, couple_id, sender):
    if sender.startswith("user:"):
        user = int(sender[5:])
        return [r[0] for r in db.execute("SELECT code FROM devices WHERE couple_id=? AND holder=?", (couple_id, user))]
    return [sender]


def invite(db, couple_id, sender, kind):
    """INVITED <id>, or NO no_partner / WAIT <seconds> (one at a time)."""
    others = _devices_of_others(db, couple_id, sender)
    if not others:
        return "NO no_partner\n"
    now = int(time.time())
    open_one = db.execute("SELECT at FROM hero_invites WHERE couple_id=? AND sender=? AND answer=0 AND at>?",
                          (couple_id, sender, now - 60)).fetchone()
    if open_one:
        return f"WAIT {60 - (now - open_one[0])}\n"
    cursor = db.execute("INSERT INTO hero_invites(couple_id,sender,kind,at) VALUES (?,?,?,?)",
                        (couple_id, sender, kind, now))
    _notify(db, others, "inv", kind)
    return f"INVITED {cursor.lastrowid}\n"


def pending_invite(db, couple_id, receiver):
    """The newest fresh invitation for this side, or None."""
    now = int(time.time())
    for row in db.execute("SELECT * FROM hero_invites WHERE couple_id=? AND answer=0 AND at>? ORDER BY id DESC",
                          (couple_id, now - INVITE_TTL)):
        if receiver not in (row["sender"],) and row["sender"] not in _devices_of(db, couple_id, receiver):
            return row
    return None


def answer_invite(db, couple_id, receiver, answer, day=None):
    """OK <kind> <answer>, or GONE when there is nothing fresh to answer."""
    row = pending_invite(db, couple_id, receiver)
    if row is None:
        return "GONE\n"
    db.execute("UPDATE hero_invites SET answer=? WHERE id=?", (answer, row["id"]))
    _notify(db, _devices_of(db, couple_id, row["sender"]), "ans", row["kind"] * 4 + answer)
    if day and answer == 1:
        home_shop.reward(db, couple_id, "invite", day)
    return f"OK {row['kind']} {answer}\n"


def leave_box(db, couple_id, sender):
    others = _devices_of_others(db, couple_id, sender)
    if not others:
        return "NO no_partner\n"
    db.execute("INSERT INTO hero_boxes(couple_id,sender,at) VALUES (?,?,?)", (couple_id, sender, int(time.time())))
    _notify(db, others, "box", 0)
    return "OK\n"


def open_box(db, couple_id, receiver, day=None):
    row = db.execute("SELECT * FROM hero_boxes WHERE couple_id=? AND opened=0 AND sender<>? ORDER BY id DESC",
                     (couple_id, receiver)).fetchone()
    if row is None or row["sender"] in _devices_of(db, couple_id, receiver):
        return "GONE\n"
    db.execute("UPDATE hero_boxes SET opened=? WHERE id=?", (int(time.time()), row["id"]))
    _notify(db, _devices_of(db, couple_id, row["sender"]), "opened", 0)
    if day:
        home_shop.reward(db, couple_id, "box", day)
    return "OK\n"


def web_together(db, couple_id, user_id):
    """For the web app: the invitation waiting for this person and an unopened box."""
    me = f"user:{user_id}"
    row = pending_invite(db, couple_id, me)
    return {"invite": {"kind": row["kind"], "at": row["at"]} if row else None}
