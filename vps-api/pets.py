"""The couple's puppies: visits, love, proposals, the wedding and the shared puppy.

Each keychain raises its own puppy and reports a short profile (phase, stage,
form, generation). Visits between the two puppies fill the love meter; with a
full meter and a ring, one grown-up puppy proposes and the other keychain
answers. The wedding starts a family: one shared puppy that both keychains
compute themselves from the same list of care actions kept here. The server
does not know the rules; it only orders the actions and gives each a time.
"""

import secrets
import time

LOVE_FULL = 4               # hearts needed to propose
VISIT_EVERY = 3 * 3600      # a visit counts for love once per three hours per keychain
PROPOSAL_TTL = 24 * 3600
CARE_KINDS = 22             # tama::Care values 0..21
GENES_LIMIT = 1 << 27       # genes::pack fits in 27 bits
NAME_BYTES = 24             # UTF-8 bytes of a pet name
GIFT_KINDS = 27             # shop::Item values
WAVE_EVERY = 120            # seconds between two "I miss you" waves of one keychain
TEAM_BONUS = 10             # coins when both played "Ловля" the same day
ADULT = 3                   # tama::Stage::adult
ALIVE = 1                   # tama::Phase::alive
FORMS = 10                  # tama::form_count
ACTIONS_PER_PAGE = 200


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
    """)
    # Added with genes and names.
    for table, column, kind in (("pet_profiles", "genes", "INTEGER NOT NULL DEFAULT 0"),
                                ("pet_profiles", "name", "TEXT NOT NULL DEFAULT ''"),
                                ("pet_couples", "proposer_name", "TEXT NOT NULL DEFAULT ''"),
                                ("pet_families", "name", "TEXT NOT NULL DEFAULT ''"),
                                ("pet_families", "mother_name", "TEXT NOT NULL DEFAULT ''"),
                                ("pet_families", "father_name", "TEXT NOT NULL DEFAULT ''")):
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


def propose(db, couple_id, code, form):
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
    db.execute("UPDATE pet_couples SET proposer=?, proposed_at=?, proposer_form=? WHERE couple_id=?",
               (code, int(time.time()), form, couple_id))  # form: the proposer's genes
    _notify(db, partners, "proposal", form)
    return "OK\n"


def answer(db, couple_id, code, yes, form):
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
        """INSERT INTO pet_families(couple_id,started,seed,generation,mother,father,mother_name,father_name)
           VALUES (?,?,?,?,?,?,?,?)""",
        (couple_id, started, seed, min(generation, 255), row["proposer_form"], form,
         theirs["name"] if theirs else "", mine["name"])).lastrowid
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
             f"NAMES {hexed(f['name'])} {hexed(f['mother_name'])} {hexed(f['father_name'])}\n"]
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

def web_summary(db, couple_id, user_id, day):
    """The couple's pets for the web app: each keychain's pet by who carries it,
    the love meter, the family of a married couple and today's "Ловля"."""
    row = _couple(db, couple_id)
    devices = db.execute("SELECT code, holder FROM devices WHERE couple_id=? ORDER BY code", (couple_id,)).fetchall()
    scores = dict(db.execute("SELECT device, best FROM pet_scores WHERE couple_id=? AND day=?", (couple_id, day)))
    result = {"love": row["love"], "loveFull": LOVE_FULL, "pets": [], "family": None,
              "team": {"me": -1, "partner": -1,
                       "bonus": db.execute("SELECT 1 FROM pet_team_days WHERE couple_id=? AND day=?",
                                           (couple_id, day)).fetchone() is not None}}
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
                          "father": {"genes": f["father"], "name": f["father_name"]}}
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
