"""Shared moments, care and device notifications."""

import time


def initialize(db):
    db.executescript("""
        CREATE TABLE IF NOT EXISTS moment_details (
            version TEXT PRIMARY KEY, reply_to TEXT, unlock_at INTEGER NOT NULL DEFAULT 0,
            delivered_at INTEGER, announced INTEGER NOT NULL DEFAULT 0
        );
        CREATE TABLE IF NOT EXISTS couple_care (
            device TEXT NOT NULL, day TEXT NOT NULL, actor INTEGER NOT NULL, kind TEXT NOT NULL,
            PRIMARY KEY(device, day, actor, kind)
        );
        CREATE TABLE IF NOT EXISTS couple_dates (
            id INTEGER PRIMARY KEY AUTOINCREMENT, device TEXT NOT NULL, title TEXT NOT NULL,
            starts INTEGER NOT NULL, photo TEXT, announced INTEGER NOT NULL DEFAULT 0
        );
        CREATE TABLE IF NOT EXISTS device_events (
            id INTEGER PRIMARY KEY AUTOINCREMENT, device TEXT NOT NULL, kind TEXT NOT NULL,
            photo TEXT, seen INTEGER NOT NULL DEFAULT 0
        );
        CREATE INDEX IF NOT EXISTS pending_device_events ON device_events(device, seen, id);
    """)


def event(db, device, kind, photo=None):
    db.execute("INSERT INTO device_events(device,kind,photo) VALUES (?,?,?)", (device, kind, photo))


def care(db, device, actor, kind, day):
    db.execute("BEGIN IMMEDIATE")
    before = care_summary(db, device, day)["people"]
    db.execute("INSERT OR IGNORE INTO couple_care VALUES (?,?,?,?)", (device, day, actor, kind))
    summary = care_summary(db, device, day)
    if before < 2 <= summary["people"]:
        event(db, device, "dog")
    db.execute("COMMIT")
    return summary


def care_summary(db, device, day):
    rows = db.execute("SELECT actor,kind FROM couple_care WHERE device=? AND day=?", (device, day)).fetchall()
    return {"people": len({row["actor"] for row in rows}),
            "feed": sum(row["kind"] == "feed" for row in rows),
            "play": sum(row["kind"] == "play" for row in rows)}


def photo_details(db, versions):
    if not versions:
        return {}
    slots = ",".join("?" for _ in versions)
    rows = db.execute(f"SELECT * FROM moment_details WHERE version IN ({slots})", versions)
    return {row["version"]: dict(row) for row in rows}


def dates(db, device):
    return [dict(row) for row in db.execute(
        "SELECT id,title,starts,photo FROM couple_dates WHERE device=? ORDER BY starts,id", (device,)
    )]


def device_state(db, device, cutoff):
    now = int(time.time())
    db.execute("BEGIN IMMEDIATE")
    unlocked = db.execute("""
        SELECT version FROM moment_details WHERE unlock_at BETWEEN 1 AND ? AND announced=0
        AND (length(version)>length(?) OR (length(version)=length(?) AND version>?))
        ORDER BY unlock_at
    """, (now, cutoff, cutoff, cutoff)).fetchall()
    for photo in unlocked:
        event(db, device, "surprise", photo["version"])
        db.execute("UPDATE moment_details SET announced=1 WHERE version=?", (photo["version"],))
    for date in db.execute("""
        SELECT id,photo FROM couple_dates WHERE device=? AND announced=0 AND starts BETWEEN ? AND ?
    """, (device, now - 86400 + 1, now)).fetchall():
        event(db, device, "date", date["photo"])
        db.execute("UPDATE couple_dates SET announced=1 WHERE id=?", (date["id"],))
    pending = db.execute(
        "SELECT id,kind,photo FROM device_events WHERE device=? AND seen=0 ORDER BY id LIMIT 1", (device,)
    ).fetchone()
    scheduled = db.execute("""
        SELECT COUNT(*) FROM moment_details WHERE unlock_at>?
        AND (length(version)>length(?) OR (length(version)=length(?) AND version>?))
    """, (now, cutoff, cutoff, cutoff)).fetchone()[0]
    next_date = db.execute("""
        SELECT MIN(starts) FROM couple_dates WHERE device=? AND starts>?
    """, (device, now - 86400 + 1)).fetchone()[0]
    db.execute("COMMIT")
    days = max(0, (next_date - now + 86399) // 86400) if next_date is not None else -1
    return pending, scheduled, days
