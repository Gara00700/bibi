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
CARE_KINDS = 17             # tama::Care values 0..16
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
    """)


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


def report(db, code, phase, stage, form, generation):
    db.execute("""INSERT INTO pet_profiles VALUES (?,?,?,?,?,?)
                  ON CONFLICT(device) DO UPDATE SET phase=excluded.phase, stage=excluded.stage,
                  form=excluded.form, generation=excluded.generation, updated=excluded.updated""",
               (code, phase, stage, form, generation, int(time.time())))


def status_line(db, couple_id, code):
    """PET <love> <partner phase> <partner stage> <partner form> <family> <actions>
    <event id> <event kind> <event arg>; -1 for an unknown partner puppy."""
    row = _couple(db, couple_id)
    partner = next((p for p in map(lambda c: _profile(db, c), _partners(db, couple_id, code)) if p), None)
    phase, stage, form = (partner["phase"], partner["stage"], partner["form"]) if partner else (-1, -1, -1)
    family = row["family"] or 0
    actions = db.execute("SELECT COALESCE(MAX(n),0) FROM pet_actions WHERE family=?", (family,)).fetchone()[0]
    pending = db.execute("SELECT id,kind,arg FROM pet_events WHERE device=? ORDER BY id LIMIT 1",
                         (code,)).fetchone()
    event = f'{pending["id"]} {pending["kind"]} {pending["arg"]}' if pending else "0 none 0"
    return f"PET {row['love']} {phase} {stage} {form} {family} {actions} {event}\n"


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
               (code, int(time.time()), form, couple_id))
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
        "INSERT INTO pet_families(couple_id,started,seed,generation,mother,father) VALUES (?,?,?,?,?,?)",
        (couple_id, started, seed, min(generation, 255), row["proposer_form"], form)).lastrowid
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
    lines = [f"FAMILY {f['id']} {f['started']} {f['seed']} {f['generation']} {f['mother']} {f['father']}\n"]
    for action in db.execute("SELECT n,at,care FROM pet_actions WHERE family=? AND n>? ORDER BY n LIMIT ?",
                             (f["id"], after, ACTIONS_PER_PAGE)):
        lines.append(f"{action['n']} {action['at']} {action['care']}\n")
    return "".join(lines)
