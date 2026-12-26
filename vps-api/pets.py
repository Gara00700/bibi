"""The couple's puppies: visits, love, proposals, the wedding and the shared puppy.

Each keychain raises its own puppy and reports a short profile (phase, stage,
form, generation). Visits between the two puppies fill the love meter; with a
full meter and a ring, one grown-up puppy proposes and the other keychain
answers. The wedding starts a family: one shared puppy that both keychains
compute themselves from the same list of care actions kept here. The server
does not know the rules; it only orders the actions and gives each a time.
"""

import hashlib
import hmac
import secrets
import time

LOVE_FULL = 4               # hearts needed to propose
VISIT_EVERY = 3 * 3600      # a visit counts for love once per three hours per keychain
PROPOSAL_TTL = 24 * 3600
CARE_KINDS = 24             # tama::Care values 0..23
GENES_LIMIT = 1 << 28       # genes::pack fits in 28 bits (bit 27: a long body)
NAME_BYTES = 24             # UTF-8 bytes of a pet name
GIFT_KINDS = 27             # shop::Item values
MOODS = 8                   # together.h: mood_count; 1..8, 0 clears
MOOD_FRESH = 12 * 3600      # a mood shows for twelve hours
HAND_FRESH = 3.5            # seconds a "holding" report lasts
TAP_FRESH = 10              # seconds a batch of heart taps is still played to the partner
TAP_GAP_MAX = 3000          # ms between two taps in a batch
TAP_BATCH = 8
HAND_TELL_EVERY = 30        # the partner is called to hold hands at most this often
WAVE_EVERY = 120            # seconds between two "I miss you" waves of one keychain
TEAM_BONUS = 10             # coins when both played "Ловля" the same day
ADULT = 3                   # tama::Stage::adult
ALIVE = 1                   # tama::Phase::alive
FORMS = 10                  # tama::form_count
ACTIONS_PER_PAGE = 200
MEET_EVERY = 3 * 3600       # a meeting nearby counts once per three hours


def initialize(db):
    db.executescript("""
        CREATE TABLE IF NOT EXISTS pet_profiles (
            device TEXT PRIMARY KEY, phase INTEGER NOT NULL, stage INTEGER NOT NULL,
            form INTEGER NOT NULL, generation INTEGER NOT NULL, updated INTEGER NOT NULL
        );
        CREATE TABLE IF NOT EXISTS pet_couples (
            couple_id INTEGER PRIMARY KEY, love INTEGER NOT NULL DEFAULT 0,
            proposer TEXT, proposed_at INTEGER, proposer_form INTEGER, family INTEGER
        );
        CREATE TABLE IF NOT EXISTS pet_visits (
            device TEXT PRIMARY KEY, counted_at INTEGER NOT NULL
        );
        CREATE TABLE IF NOT EXISTS pet_families (
            id INTEGER PRIMARY KEY AUTOINCREMENT, couple_id INTEGER NOT NULL, started INTEGER NOT NULL,
            seed INTEGER NOT NULL, generation INTEGER NOT NULL, mother INTEGER NOT NULL, father INTEGER NOT NULL
        );
        CREATE TABLE IF NOT EXISTS pet_actions (
            family INTEGER NOT NULL, n INTEGER NOT NULL, at INTEGER NOT NULL, care INTEGER NOT NULL,
            device TEXT NOT NULL, PRIMARY KEY(family, n)
        );
        CREATE TABLE IF NOT EXISTS pet_events (
            id INTEGER PRIMARY KEY AUTOINCREMENT, device TEXT NOT NULL, kind TEXT NOT NULL,
            arg INTEGER NOT NULL DEFAULT 0
        );
        CREATE INDEX IF NOT EXISTS pet_events_by_device ON pet_events(device, id);
        CREATE TABLE IF NOT EXISTS pet_waves (device TEXT PRIMARY KEY, at INTEGER NOT NULL);
        CREATE TABLE IF NOT EXISTS pet_scores (
            couple_id INTEGER NOT NULL, day TEXT NOT NULL, device TEXT NOT NULL, best INTEGER NOT NULL,
            PRIMARY KEY(couple_id, day, device)
        );
        CREATE TABLE IF NOT EXISTS pet_team_days (couple_id INTEGER NOT NULL, day TEXT NOT NULL,
                                                  PRIMARY KEY(couple_id, day));
        CREATE TABLE IF NOT EXISTS pet_hands (device TEXT PRIMARY KEY, holding INTEGER NOT NULL, at REAL NOT NULL,
                                              told REAL);
        CREATE TABLE IF NOT EXISTS pet_taps (device TEXT PRIMARY KEY, seq INTEGER NOT NULL, gaps TEXT NOT NULL,
                                             at REAL NOT NULL, told REAL);
        CREATE TABLE IF NOT EXISTS pet_moods (person TEXT PRIMARY KEY, mood INTEGER NOT NULL, at INTEGER NOT NULL);
        CREATE TABLE IF NOT EXISTS pet_web_gifts (user INTEGER NOT NULL, day TEXT NOT NULL, PRIMARY KEY(user, day));
        CREATE TABLE IF NOT EXISTS pet_near (couple_id INTEGER PRIMARY KEY, secret BLOB NOT NULL,
                                             met_at INTEGER NOT NULL DEFAULT 0);
        CREATE TABLE IF NOT EXISTS pet_meets (device TEXT PRIMARY KEY, at INTEGER NOT NULL);
        CREATE TABLE IF NOT EXISTS pet_duels (
            couple_id INTEGER PRIMARY KEY, host TEXT NOT NULL, guest TEXT, seed INTEGER NOT NULL,
            created REAL NOT NULL, starts REAL, host_score INTEGER NOT NULL DEFAULT 0,
            guest_score INTEGER NOT NULL DEFAULT 0, host_done INTEGER NOT NULL DEFAULT 0,
            guest_done INTEGER NOT NULL DEFAULT 0
        );
    """)
    # Added with genes and names.
    for table, column, kind in (("pet_profiles", "genes", "INTEGER NOT NULL DEFAULT 0"),
                                ("pet_profiles", "name", "TEXT NOT NULL DEFAULT ''"),
                                ("pet_couples", "proposer_name", "TEXT NOT NULL DEFAULT ''"),
                                ("pet_families", "name", "TEXT NOT NULL DEFAULT ''"),
                                ("pet_families", "mother_name", "TEXT NOT NULL DEFAULT ''"),
                                ("pet_families", "father_name", "TEXT NOT NULL DEFAULT ''"),
                                # Grandparents: the parents of the proposer's and the answerer's pets.
                                ("pet_couples", "proposer_mother", "INTEGER NOT NULL DEFAULT 0"),
                                ("pet_couples", "proposer_father", "INTEGER NOT NULL DEFAULT 0"),
                                ("pet_families", "mother_mother", "INTEGER NOT NULL DEFAULT 0"),
                                ("pet_families", "mother_father", "INTEGER NOT NULL DEFAULT 0"),
                                ("pet_families", "father_mother", "INTEGER NOT NULL DEFAULT 0"),
                                ("pet_families", "father_father", "INTEGER NOT NULL DEFAULT 0")):
        if column not in {row[1] for row in db.execute(f"PRAGMA table_info({table})")}:
            db.execute(f"ALTER TABLE {table} ADD COLUMN {column} {kind}")


def _couple(db, couple_id):
    db.execute("INSERT OR IGNORE INTO pet_couples(couple_id) VALUES (?)", (couple_id,))
    return db.execute("SELECT * FROM pet_couples WHERE couple_id=?", (couple_id,)).fetchone()


def _partners(db, couple_id, code):
    return [row[0] for row in db.execute(
        "SELECT code FROM devices WHERE couple_id=? AND code<>? ORDER BY code", (couple_id, code))]


def _profile(db, code):
    return db.execute("SELECT * FROM pet_profiles WHERE device=?", (code,)).fetchone()


def _notify(db, devices, kind, arg=0):
    for device in devices:
        db.execute("INSERT INTO pet_events(device,kind,arg) VALUES (?,?,?)", (device, kind, arg))


def _adult(profile):
    return profile is not None and profile["phase"] == ALIVE and profile["stage"] == ADULT


def decode_name(text):
    """A pet name sent as hex of its UTF-8 bytes; None when it is not one."""
    try:
        name = bytes.fromhex(text).decode("utf-8")
    except ValueError:
        return None
    if len(name.encode()) > NAME_BYTES or any(ch < " " for ch in name):
        return None
    return name


def report(db, code, phase, stage, form, generation, genes=0, name=""):
    db.execute("""INSERT INTO pet_profiles(device,phase,stage,form,generation,updated,genes,name)
                  VALUES (?,?,?,?,?,?,?,?)
                  ON CONFLICT(device) DO UPDATE SET phase=excluded.phase, stage=excluded.stage,
                  form=excluded.form, generation=excluded.generation, updated=excluded.updated,
                  genes=excluded.genes, name=excluded.name""",
               (code, phase, stage, form, generation, int(time.time()), genes, name))


def rename_family(db, couple_id, name):
    row = _couple(db, couple_id)
    if not row["family"]:
        return False
    db.execute("UPDATE pet_families SET name=? WHERE id=?", (name, row["family"]))
    return True


def status_line(db, couple_id, code):
    """PET <love> <partner phase> <partner stage> <partner form> <partner genes> <family>
    <actions> <event id> <event kind> <event arg>; -1 for an unknown partner pet.
    A second line PARTNER <hex name> follows when the partner's pet has a name."""
    row = _couple(db, couple_id)
    partner = next((p for p in map(lambda c: _profile(db, c), _partners(db, couple_id, code)) if p), None)
    phase, stage, form, genes = ((partner["phase"], partner["stage"], partner["form"], partner["genes"])
                                 if partner else (-1, -1, -1, 0))
    family = row["family"] or 0
    actions = db.execute("SELECT COALESCE(MAX(n),0) FROM pet_actions WHERE family=?", (family,)).fetchone()[0]
    pending = db.execute("SELECT id,kind,arg FROM pet_events WHERE device=? ORDER BY id LIMIT 1",
                         (code,)).fetchone()
    event = f'{pending["id"]} {pending["kind"]} {pending["arg"]}' if pending else "0 none 0"
    line = f"PET {row['love']} {phase} {stage} {form} {genes} {family} {actions} {event}\n"
    if partner and partner["name"]:
        line += f"PARTNER {partner['name'].encode().hex()}\n"
    return line


def seen(db, code, event_id):
    db.execute("DELETE FROM pet_events WHERE device=? AND id<=?", (code, event_id))


def visit(db, couple_id, code, form):
    """The puppy of this keychain visits the partner's. Returns the reply line."""
    row = _couple(db, couple_id)
    partners = _partners(db, couple_id, code)
    if not partners:
        return "NO no_partner\n"
    if row["family"]:
        return "NO family\n"
    now = int(time.time())
    last = db.execute("SELECT counted_at FROM pet_visits WHERE device=?", (code,)).fetchone()
    if last and now - last[0] < VISIT_EVERY:
        return f"WAIT {VISIT_EVERY - (now - last[0])}\n"
    db.execute("INSERT OR REPLACE INTO pet_visits VALUES (?,?)", (code, now))
    love = min(LOVE_FULL, row["love"] + 1)
    db.execute("UPDATE pet_couples SET love=? WHERE couple_id=?", (love, couple_id))
    _notify(db, partners, "visit", form)
    return f"LOVE {love}\n"


def propose(db, couple_id, code, form, parents=(0, 0)):
    row = _couple(db, couple_id)
    partners = _partners(db, couple_id, code)
    if not partners:
        return "NO no_partner\n"
    if row["family"]:
        return "NO family\n"
    if row["love"] < LOVE_FULL:
        return "NO love\n"
    if not _adult(_profile(db, code)):
        return "NO young\n"
    if not any(_adult(_profile(db, partner)) for partner in partners):
        return "NO partner_young\n"
    db.execute("UPDATE pet_couples SET proposer=?, proposed_at=?, proposer_form=?, proposer_mother=?, "
               "proposer_father=? WHERE couple_id=?",
               (code, int(time.time()), form, *parents, couple_id))  # form: the proposer's genes
    _notify(db, partners, "proposal", form)
    return "OK\n"


def answer(db, couple_id, code, yes, form, parents=(0, 0)):
    row = _couple(db, couple_id)
    proposer = row["proposer"]
    if (not proposer or proposer == code or row["family"] or
            int(time.time()) - (row["proposed_at"] or 0) > PROPOSAL_TTL):
        return "NO expired\n"
    db.execute("UPDATE pet_couples SET proposer=NULL, proposed_at=NULL WHERE couple_id=?", (couple_id,))
    db.execute("DELETE FROM pet_events WHERE device=? AND kind='proposal'", (code,))
    if not yes:
        _notify(db, [proposer], "declined")
        return "OK\n"
    mine, theirs = _profile(db, code), _profile(db, proposer)
    if not _adult(mine):
        return "NO young\n"
    generation = max(mine["generation"], theirs["generation"] if theirs else 1) + 1
    started = int(time.time()) // 60 * 60
    seed = secrets.randbelow(0xFFFFFFFE) + 1
    family = db.execute(
        """INSERT INTO pet_families(couple_id,started,seed,generation,mother,father,mother_name,father_name,
           mother_mother,mother_father,father_mother,father_father) VALUES (?,?,?,?,?,?,?,?,?,?,?,?)""",
        (couple_id, started, seed, min(generation, 255), row["proposer_form"], form,
         theirs["name"] if theirs else "", mine["name"], row["proposer_mother"], row["proposer_father"],
         *parents)).lastrowid
    db.execute("UPDATE pet_couples SET family=? WHERE couple_id=?", (family, couple_id))
    _notify(db, [proposer, code], "wedding", family)
    return f"FAMILY {family}\n"


def act(db, couple_id, code, care, at):
    """Appends a care action of the shared puppy. Times never go backwards and
    never into the future, so every keychain replays the same story."""
    row = _couple(db, couple_id)
    if not row["family"]:
        return None
    family = db.execute("SELECT started FROM pet_families WHERE id=?", (row["family"],)).fetchone()
    last = db.execute("SELECT MAX(n), MAX(at) FROM pet_actions WHERE family=?", (row["family"],)).fetchone()
    n = (last[0] or 0) + 1
    at = min(max(at, last[1] or 0, family["started"]), int(time.time()))
    db.execute("INSERT INTO pet_actions VALUES (?,?,?,?,?)", (row["family"], n, at, care, code))
    return f"ACT {n} {at} {care}\n"


def family_lines(db, couple_id, after):
    row = _couple(db, couple_id)
    if not row["family"]:
        return None
    f = db.execute("SELECT * FROM pet_families WHERE id=?", (row["family"],)).fetchone()
    hexed = lambda text: text.encode().hex() or "-"
    lines = [f"FAMILY {f['id']} {f['started']} {f['seed']} {f['generation']} {f['mother']} {f['father']}\n",
             # The grandparents' genes follow the names; older keychains read only the names.
             f"NAMES {hexed(f['name'])} {hexed(f['mother_name'])} {hexed(f['father_name'])} "
             f"{f['mother_mother']} {f['mother_father']} {f['father_mother']} {f['father_father']}\n"]
    for action in db.execute("SELECT n,at,care FROM pet_actions WHERE family=? AND n>? ORDER BY n LIMIT ?",
                             (f["id"], after, ACTIONS_PER_PAGE)):
        lines.append(f"{action['n']} {action['at']} {action['care']}\n")
    return "".join(lines)


def gift(db, couple_id, code, item):
    """Sends a shop item from this keychain's bag to the partner's."""
    partners = _partners(db, couple_id, code)
    if not partners:
        return "NO no_partner\n"
    _notify(db, partners, "gift", item)
    return "OK\n"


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


def meet(db, couple_id, code):
    """Both keychains saw each other over Bluetooth. Each one is rewarded once in
    three hours (MET <love>, or WAIT <seconds>); the couple gets one heart of
    love per meeting, not two, until the wedding."""
    partners = _partners(db, couple_id, code)
    if not partners:
        return "NO no_partner\n"
    now = int(time.time())
    last = db.execute("SELECT at FROM pet_meets WHERE device=?", (code,)).fetchone()
    if last and now - last[0] < MEET_EVERY:
        return f"WAIT {MEET_EVERY - (now - last[0])}\n"
    db.execute("INSERT OR REPLACE INTO pet_meets VALUES (?,?)", (code, now))
    _near_secret(db, couple_id)
    row = _couple(db, couple_id)
    love = row["love"]
    met_at = db.execute("SELECT met_at FROM pet_near WHERE couple_id=?", (couple_id,)).fetchone()[0]
    if now - met_at >= MEET_EVERY:
        db.execute("UPDATE pet_near SET met_at=? WHERE couple_id=?", (now, couple_id))
        if not row["family"]:
            love = min(LOVE_FULL, love + 1)
            db.execute("UPDATE pet_couples SET love=? WHERE couple_id=?", (love, couple_id))
    return f"MET {love}\n"


def score(db, couple_id, code, caught, day):
    """A "Ловля" result. When both keychains played today, both get the team
    bonus once. Replies TEAM <best here> <best of the partner, -1 if none>."""
    db.execute("""INSERT INTO pet_scores VALUES (?,?,?,?)
                  ON CONFLICT(couple_id, day, device) DO UPDATE SET best=MAX(best, excluded.best)""",
               (couple_id, day, code, caught))
    rows = dict(db.execute("SELECT device, best FROM pet_scores WHERE couple_id=? AND day=?", (couple_id, day)))
    partners = _partners(db, couple_id, code)
    theirs = max((rows[p] for p in partners if p in rows), default=-1)
    if theirs >= 0 and db.execute("INSERT OR IGNORE INTO pet_team_days VALUES (?,?)", (couple_id, day)).rowcount:
        _notify(db, [code, *partners], "team", rows[code] + theirs)
    return f"TEAM {rows[code]} {theirs}\n"


# ----------------------------------------------------------- the web app

def web_summary(db, couple_id, user_id, day, partner_id=None):
    """The couple's pets for the web app: each keychain's pet by who carries it,
    the love meter, the family of a married couple and today's "Ловля"."""
    row = _couple(db, couple_id)
    devices = db.execute("SELECT code, holder FROM devices WHERE couple_id=? ORDER BY code", (couple_id,)).fetchall()
    scores = dict(db.execute("SELECT device, best FROM pet_scores WHERE couple_id=? AND day=?", (couple_id, day)))
    result = {"love": row["love"], "loveFull": LOVE_FULL, "pets": [], "family": None,
              "team": {"me": -1, "partner": -1,
                       "bonus": db.execute("SELECT 1 FROM pet_team_days WHERE couple_id=? AND day=?",
                                           (couple_id, day)).fetchone() is not None}}
    result["moods"] = {"me": _mood(db, f"u{user_id}"), "partner": _mood(db, f"u{partner_id}") if partner_id else None}
    for device in devices:
        who = None if device["holder"] is None else "me" if device["holder"] == user_id else "partner"
        if who and device["code"] in scores:
            result["team"][who] = max(result["team"][who], scores[device["code"]])
        profile = _profile(db, device["code"])
        if profile is None:
            continue
        result["pets"].append({"who": who, "name": profile["name"], "genes": profile["genes"],
                               "phase": profile["phase"], "stage": profile["stage"], "form": profile["form"],
                               "generation": profile["generation"], "updated": profile["updated"]})
    # Every wedding of the couple, newest first: the current family and the generations before it.
    describe = lambda f: {"name": f["name"], "generation": f["generation"], "started": f["started"],
                          "mother": {"genes": f["mother"], "name": f["mother_name"]},
                          "father": {"genes": f["father"], "name": f["father_name"]},
                          "grandparents": [f["mother_mother"], f["mother_father"], f["father_mother"],
                                           f["father_father"]]}
    families = db.execute("SELECT * FROM pet_families WHERE couple_id=? ORDER BY id DESC", (couple_id,)).fetchall()
    result["family"] = next((describe(f) for f in families if f["id"] == row["family"]), None)
    result["history"] = [describe(f) for f in families if f["id"] != row["family"]]
    return result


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


# ------------------------------------------------- "Ловля" together, live

DUEL_WAIT = 60              # seconds a keychain waits for the other one to join
DUEL_LEAD = 3               # seconds from both joined to the first bone
DUEL_LENGTH = 20 + DUEL_LEAD + 30   # a finished or abandoned game is forgotten after this


def _duel(db, couple_id):
    row = db.execute("SELECT * FROM pet_duels WHERE couple_id=?", (couple_id,)).fetchone()
    now = time.time()
    if row and ((row["starts"] is None and now - row["created"] > DUEL_WAIT) or
                (row["starts"] is not None and now - row["starts"] > DUEL_LENGTH)):
        db.execute("DELETE FROM pet_duels WHERE couple_id=?", (couple_id,))
        row = None
    return row


def duel_join(db, couple_id, code):
    """Both keychains call this until it says GO <seed> <milliseconds to the start>.
    The first one opens the game and the partner's keychain is invited."""
    row = _duel(db, couple_id)
    now = time.time()
    if row is None:
        partners = _partners(db, couple_id, code)
        if not partners:
            return "NO no_partner\n"
        db.execute("INSERT INTO pet_duels(couple_id,host,seed,created) VALUES (?,?,?,?)",
                   (couple_id, code, secrets.randbelow(0xFFFFFFFE) + 1, now))
        _notify(db, partners, "duel")
        return "WAIT\n"
    if row["host"] != code and row["guest"] is None:
        db.execute("UPDATE pet_duels SET guest=?, starts=? WHERE couple_id=?", (code, now + DUEL_LEAD, couple_id))
        row = db.execute("SELECT * FROM pet_duels WHERE couple_id=?", (couple_id,)).fetchone()
    if code not in (row["host"], row["guest"]):
        return "NO busy\n"
    if row["starts"] is None:
        return "WAIT\n"
    return f"GO {row['seed']} {max(0, round((row['starts'] - now) * 1000))}\n"


def duel_score(db, couple_id, code, caught, done):
    """The running score of this keychain; replies SCORE <partner's> <1 when the partner finished>."""
    row = _duel(db, couple_id)
    if row is None or row["starts"] is None or code not in (row["host"], row["guest"]):
        return "NO duel\n"
    me, them = ("host", "guest") if code == row["host"] else ("guest", "host")
    db.execute(f"UPDATE pet_duels SET {me}_score=MAX({me}_score, ?), {me}_done=MAX({me}_done, ?) WHERE couple_id=?",
               (caught, int(done), couple_id))
    return f"SCORE {row[them + '_score']} {row[them + '_done']}\n"


def duel_leave(db, couple_id, code):
    """Gives up waiting, or leaves a game that has not started."""
    row = _duel(db, couple_id)
    if row and code in (row["host"], row["guest"]) and row["starts"] is None:
        db.execute("DELETE FROM pet_duels WHERE couple_id=?", (couple_id,))
    return "OK\n"


WEB_GIFT = 2                # shop::Item::ice_cream: the app has no coins, so one treat a day is free


def web_gift(db, couple_id, user_id, day):
    """A treat from the web app to the partner's keychains, once a day per person.
    Returns None when sent, else the reason: no_partner or tomorrow."""
    devices = [code for code, holder in db.execute(
        "SELECT code, holder FROM devices WHERE couple_id=? ORDER BY code", (couple_id,)) if holder != user_id]
    if not devices:
        return "no_partner"
    if not db.execute("INSERT OR IGNORE INTO pet_web_gifts VALUES (?,?)", (user_id, day)).rowcount:
        return "tomorrow"
    _notify(db, devices, "gift", WEB_GIFT)
    return None


# ------------------------------------------------- moods and holding hands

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
