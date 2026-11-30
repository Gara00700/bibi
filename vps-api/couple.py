"""Shared moments, care, dates and keychain notifications of a couple."""

import time
from datetime import date as Date

# Notifications every firmware understands. Newer kinds ("r-<reaction>" for a
# reaction to your photo and "together" for an anniversary) are sent only to
# keychains that ask for album format 4.
LEGACY_EVENTS = ("heart", "dog", "date", "surprise")


def initialize(db):
    db.executescript("""
        CREATE TABLE IF NOT EXISTS moment_details (
            version TEXT PRIMARY KEY, reply_to TEXT, unlock_at INTEGER NOT NULL DEFAULT 0,
            delivered_at INTEGER, announced INTEGER NOT NULL DEFAULT 0
        );
        CREATE TABLE IF NOT EXISTS deliveries (
            version TEXT NOT NULL, device TEXT NOT NULL, delivered_at INTEGER NOT NULL,
            PRIMARY KEY(version, device)
        );
        CREATE TABLE IF NOT EXISTS reactions (
            version TEXT NOT NULL, user_id INTEGER NOT NULL, kind TEXT NOT NULL,
            PRIMARY KEY(version, user_id)
        );
        CREATE TABLE IF NOT EXISTS care (
            couple_id INTEGER NOT NULL, day TEXT NOT NULL, actor INTEGER NOT NULL, kind TEXT NOT NULL,
            PRIMARY KEY(couple_id, day, actor, kind)
        );
        CREATE TABLE IF NOT EXISTS dates (
            id INTEGER PRIMARY KEY AUTOINCREMENT, couple_id INTEGER NOT NULL, title TEXT NOT NULL,
            starts INTEGER NOT NULL, photo TEXT, announced INTEGER NOT NULL DEFAULT 0
        );
        CREATE TABLE IF NOT EXISTS device_events (
            id INTEGER PRIMARY KEY AUTOINCREMENT, device TEXT NOT NULL, kind TEXT NOT NULL,
            photo TEXT, seen INTEGER NOT NULL DEFAULT 0, date_id INTEGER
        );
        CREATE INDEX IF NOT EXISTS pending_device_events ON device_events(device, seen, id);
    """)
    columns = {row["name"] for row in db.execute("PRAGMA table_info(moment_details)")}
    if "couple_id" not in columns:
        db.execute("ALTER TABLE moment_details ADD COLUMN couple_id INTEGER")
    if "sender" not in columns:
        db.execute("ALTER TABLE moment_details ADD COLUMN sender INTEGER")
    if not any(row["name"] == "date_id" for row in db.execute("PRAGMA table_info(device_events)")):
        db.execute("ALTER TABLE device_events ADD COLUMN date_id INTEGER")


def adopt_single_device(db, code, couple_id, cutoff, has_reactions, holder):
    """Move the first keychain's album, reactions, dates and care to its couple."""
    db.execute("""
        UPDATE moment_details SET couple_id=? WHERE couple_id IS NULL
        AND (length(version)>length(?) OR (length(version)=length(?) AND version>?))
    """, (couple_id, str(cutoff), str(cutoff), str(cutoff)))
    db.execute("""
        INSERT OR IGNORE INTO deliveries(version,device,delivered_at)
        SELECT version, ?, delivered_at FROM moment_details WHERE couple_id=? AND delivered_at IS NOT NULL
    """, (code, couple_id))
    tables = {row[0] for row in db.execute("SELECT name FROM sqlite_master WHERE type='table'")}
    if has_reactions:
        db.execute("""INSERT OR IGNORE INTO reactions(version,user_id,kind)
                      SELECT version, ?, kind FROM photo_reactions WHERE device=?""", (holder, code))
    if "couple_care" in tables:
        db.execute("""INSERT OR IGNORE INTO care(couple_id,day,actor,kind)
                      SELECT ?, day, actor, kind FROM couple_care WHERE device=?""", (couple_id, code))
    if "couple_dates" in tables:
        for row in db.execute("SELECT * FROM couple_dates WHERE device=?", (code,)).fetchall():
            new_id = db.execute("INSERT INTO dates(couple_id,title,starts,photo,announced) VALUES (?,?,?,?,?)",
                                (couple_id, row["title"], row["starts"], row["photo"], row["announced"])).lastrowid
            db.execute("UPDATE device_events SET date_id=? WHERE device=? AND date_id=?",
                       (new_id, code, row["id"]))


def adopt_files(db, couple_id, versions):
    """Album files from before photo metadata existed belong to the first couple."""
    for version in versions:
        db.execute("""INSERT INTO moment_details(version, couple_id) VALUES (?,?)
                      ON CONFLICT(version) DO UPDATE SET couple_id=COALESCE(couple_id, excluded.couple_id)""",
                   (str(version), couple_id))


def merge(db, source, target):
    db.execute("UPDATE moment_details SET couple_id=? WHERE couple_id=?", (target, source))
    db.execute("UPDATE OR IGNORE care SET couple_id=? WHERE couple_id=?", (target, source))
    db.execute("DELETE FROM care WHERE couple_id=?", (source,))
    db.execute("UPDATE dates SET couple_id=? WHERE couple_id=?", (target, source))


# ------------------------------------------------------------------- photos

def album(db, couple_id, now, include_scheduled=False):
    rows = db.execute("SELECT version, unlock_at FROM moment_details WHERE couple_id=?", (couple_id,))
    return sorted(int(row["version"]) for row in rows if include_scheduled or row["unlock_at"] <= now)


def add_photo(db, version, couple_id, sender, reply_to, unlock_at):
    db.execute("INSERT INTO moment_details(version,couple_id,sender,reply_to,unlock_at) VALUES (?,?,?,?,?)",
               (str(version), couple_id, sender, reply_to, unlock_at))


def photo_row(db, version):
    return db.execute("SELECT * FROM moment_details WHERE version=?", (version,)).fetchone()


def recipients(db, couple_id, sender):
    """Keychains that should receive something from sender (None: from nobody)."""
    return [row[0] for row in db.execute("""
        SELECT code FROM devices WHERE couple_id=? AND (holder IS NULL OR ? IS NULL OR holder<>?)
        ORDER BY code
    """, (couple_id, sender, sender))]


def devices_held_by(db, couple_id, user):
    return [row[0] for row in db.execute(
        "SELECT code FROM devices WHERE couple_id=? AND holder=?", (couple_id, user))]


def mark_all_delivered(db, couple_id, code):
    db.execute("""INSERT OR IGNORE INTO deliveries(version,device,delivered_at)
                  SELECT version, ?, ? FROM moment_details WHERE couple_id=?""",
               (code, int(time.time()), couple_id))


def deliver(db, version, code):
    db.execute("INSERT OR IGNORE INTO deliveries VALUES (?,?,?)", (version, code, int(time.time())))


def next_delivery(db, couple_id, code, holder, available):
    """The oldest photo from the other person this keychain has not shown yet."""
    for row in db.execute("""
        SELECT version FROM moment_details AS m WHERE couple_id=? AND unlock_at=0
        AND (? IS NULL OR sender IS NULL OR sender<>?)
        AND NOT EXISTS (SELECT 1 FROM deliveries AS d WHERE d.version=m.version AND d.device=?)
        ORDER BY length(version), version
    """, (couple_id, holder, holder, code)):
        if row["version"] in available:
            return row["version"]
    return "0"


def photo_details(db, couple_id, versions, viewer):
    """Sender, reaction of the other person and delivery state for the web app."""
    if not versions:
        return {}
    slots = ",".join("?" for _ in versions)
    rows = {row["version"]: dict(row) for row in db.execute(
        f"SELECT * FROM moment_details WHERE couple_id=? AND version IN ({slots})", (couple_id, *versions))}
    reactions = {}
    for row in db.execute(f"SELECT version, user_id, kind FROM reactions WHERE version IN ({slots})", versions):
        reactions.setdefault(row["version"], {})[row["user_id"]] = row["kind"]
    devices = {row["code"]: row["holder"] for row in db.execute(
        "SELECT code, holder FROM devices WHERE couple_id=?", (couple_id,))}
    delivered = {}
    for row in db.execute(f"SELECT version, device FROM deliveries WHERE version IN ({slots})", versions):
        delivered.setdefault(row["version"], set()).add(row["device"])
    for version, row in rows.items():
        sender = row["sender"]
        targets = [code for code, holder in devices.items()
                   if holder is None or sender is None or holder != sender]
        row["delivered"] = (any(code in delivered.get(version, ()) for code in targets)
                            if targets else None)
        row["reactions"] = reactions.get(version, {})
    return rows


def react(db, couple_id, version, user, kind):
    db.execute("""INSERT INTO reactions(version,user_id,kind) VALUES (?,?,?)
                  ON CONFLICT(version,user_id) DO UPDATE SET kind=excluded.kind""", (version, user, kind))
    row = photo_row(db, version)
    sender = row["sender"] if row else None
    if sender is not None and sender != user:
        for code in devices_held_by(db, couple_id, sender):
            event(db, code, "r-" + kind, version)


# ---------------------------------------------------------- care and dates

def event(db, device, kind, photo=None, date_id=None):
    db.execute("INSERT INTO device_events(device,kind,photo,date_id) VALUES (?,?,?,?)",
               (device, kind, photo, date_id))


def event_for_all(db, couple_id, kind, photo=None, date_id=None):
    for row in db.execute("SELECT code FROM devices WHERE couple_id=?", (couple_id,)).fetchall():
        event(db, row[0], kind, photo, date_id)


def care(db, couple_id, actor, kind, day):
    db.execute("BEGIN IMMEDIATE")
    before = care_summary(db, couple_id, day)["people"]
    db.execute("INSERT OR IGNORE INTO care VALUES (?,?,?,?)", (couple_id, day, actor, kind))
    summary = care_summary(db, couple_id, day)
    if before < 2 <= summary["people"]:
        event_for_all(db, couple_id, "dog")
    db.execute("COMMIT")
    return summary


def care_summary(db, couple_id, day):
    rows = db.execute("SELECT actor,kind FROM care WHERE couple_id=? AND day=?", (couple_id, day)).fetchall()
    return {"people": len({row["actor"] for row in rows}),
            "feed": sum(row["kind"] == "feed" for row in rows),
            "play": sum(row["kind"] == "play" for row in rows)}


def dates(db, couple_id):
    return [dict(row) for row in db.execute(
        "SELECT id,title,starts,photo FROM dates WHERE couple_id=? ORDER BY starts,id", (couple_id,))]


def remove_date(db, couple_id, date_id):
    db.execute("BEGIN IMMEDIATE")
    db.execute("DELETE FROM dates WHERE couple_id=? AND id=?", (couple_id, date_id))
    db.execute("""DELETE FROM device_events WHERE date_id=? AND device IN
                  (SELECT code FROM devices WHERE couple_id=?)""", (date_id, couple_id))
    db.execute("COMMIT")


def together_days(since, today):
    """Whole days since the start of the relationship, or -1 when unknown."""
    if not since:
        return -1
    return max(0, (Date.fromisoformat(today) - Date.fromisoformat(since)).days)


def is_anniversary(since, today):
    if not since:
        return False
    start, now = Date.fromisoformat(since), Date.fromisoformat(today)
    days = (now - start).days
    yearly = now.year > start.year and (now.month, now.day) == (start.month, start.day)
    return days > 0 and (days % 100 == 0 or yearly)


def device_state(db, couple_id, code, holder, available, present, today, modern):
    """Announce due surprises, dates and anniversaries, then report this keychain's
    first pending notification, scheduled surprises, days to the next date and
    days together."""
    now = int(time.time())
    db.execute("BEGIN IMMEDIATE")
    for photo in db.execute("""
        SELECT version, sender FROM moment_details WHERE couple_id=? AND unlock_at BETWEEN 1 AND ?
        AND announced=0 ORDER BY unlock_at
    """, (couple_id, now)).fetchall():
        if photo["version"] in available:
            for device in recipients(db, couple_id, photo["sender"]):
                event(db, device, "surprise", photo["version"])
        db.execute("UPDATE moment_details SET announced=1 WHERE version=?", (photo["version"],))
    for row in db.execute("""
        SELECT id, photo FROM dates WHERE couple_id=? AND announced=0 AND starts BETWEEN ? AND ?
    """, (couple_id, now - 86400 + 1, now)).fetchall():
        event_for_all(db, couple_id, "date", row["photo"] if row["photo"] in available else None, row["id"])
        db.execute("UPDATE dates SET announced=1 WHERE id=?", (row["id"],))
    info = db.execute("SELECT together_since, announced_day FROM couples WHERE id=?", (couple_id,)).fetchone()
    since = info["together_since"] if info else None
    if is_anniversary(since, today) and info["announced_day"] != today:
        event_for_all(db, couple_id, "together")
        db.execute("UPDATE couples SET announced_day=? WHERE id=?", (today, couple_id))

    kinds = "" if modern else f"AND kind IN ({','.join(repr(kind) for kind in LEGACY_EVENTS)})"
    pending = None
    for row in db.execute(
        f"SELECT id,kind,photo FROM device_events WHERE device=? AND seen=0 {kinds} ORDER BY id", (code,)
    ).fetchall():
        pending = dict(row)
        if pending["kind"].startswith("r-"):
            pending["photo"] = None  # The keychain shows an icon, not the photo.
        if pending["photo"] and pending["photo"] not in available:
            if pending["kind"] == "surprise":
                db.execute("DELETE FROM device_events WHERE id=?", (pending["id"],))
                pending = None
                continue
            pending["photo"] = None
        break
    scheduled = sum(row["version"] in present for row in db.execute("""
        SELECT version FROM moment_details WHERE couple_id=? AND unlock_at>?
        AND (? IS NULL OR sender IS NULL OR sender<>?)
    """, (couple_id, now, holder, holder)))
    next_date = db.execute("SELECT MIN(starts) FROM dates WHERE couple_id=? AND starts>?",
                           (couple_id, now - 86400 + 1)).fetchone()[0]
    db.execute("COMMIT")
    days = max(0, (next_date - now + 86399) // 86400) if next_date is not None else -1
    return pending, scheduled, days, together_days(since, today)
