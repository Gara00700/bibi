"""Accounts, couples and the BIBI keychains that belong to them.

A couple is one or two accounts. Each couple holds up to two keychains; a
keychain's holder is the person who carries it. Photos from one person are
delivered to the other person's keychain.

Keychains identify themselves with a code (derived from the chip's MAC) and a
secret key the keychain generates itself. The server learns the key when a
signed-in person confirms the pairing code shown on that keychain's screen.
The first BIBI ran firmware with one shared key compiled in; it keeps working
through BIBI_DEVICE_CODE and BIBI_DEVICE_KEY until it is reflashed.
"""

import hashlib
import hmac
import re
import secrets
import sqlite3
import time
from contextlib import contextmanager
from pathlib import Path

import couple
import together as link
import home_shop


SESSION_TTL = 30 * 24 * 60 * 60
PAIR_TTL = 10 * 60
PAIR_ALPHABET = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"
COOKIE_NAME = "__Host-bibi"
DEFAULT_PHOTO_SECONDS = 10
MAX_DEVICES = 2
EMAIL = re.compile(r"[^@\s]+@[^@\s]+\.[^@\s]+")
DEVICE_CODE = re.compile(r"BIBI-[0-9A-Z]{5,12}")
DEVICE_KEY = re.compile(r"[0-9a-f]{64}")
SCHEMA_VERSION = 2


def password_hash(password: str, salt: bytes) -> bytes:
    return hashlib.scrypt(password.encode(), salt=salt, n=2**14, r=8, p=1)


def digest(value: str) -> str:
    return hashlib.sha256(value.encode()).hexdigest()


class Accounts:
    def __init__(self, path: Path, legacy_code=None, legacy_key=None):
        self.path = path
        self.legacy_code = legacy_code
        self.legacy_key = legacy_key

    @contextmanager
    def connect(self):
        db = sqlite3.connect(self.path, timeout=5, isolation_level=None)
        db.row_factory = sqlite3.Row
        db.execute("PRAGMA foreign_keys = ON")
        try:
            yield db
        finally:
            db.close()

    # ------------------------------------------------------------------ schema

    def initialize(self):
        with self.connect() as db:
            db.execute("PRAGMA journal_mode = WAL")
            db.executescript("""
                CREATE TABLE IF NOT EXISTS users (
                    id INTEGER PRIMARY KEY,
                    email TEXT UNIQUE NOT NULL,
                    name TEXT NOT NULL,
                    salt BLOB NOT NULL,
                    hash BLOB NOT NULL
                );
                CREATE TABLE IF NOT EXISTS sessions (
                    digest TEXT PRIMARY KEY,
                    user_id INTEGER NOT NULL REFERENCES users(id),
                    expires INTEGER NOT NULL
                );
                CREATE TABLE IF NOT EXISTS devices (
                    code TEXT PRIMARY KEY,
                    owner INTEGER REFERENCES users(id),
                    challenge TEXT,
                    expires INTEGER NOT NULL DEFAULT 0
                );
                CREATE TABLE IF NOT EXISTS ownership_resets (
                    device TEXT NOT NULL,
                    token TEXT NOT NULL,
                    cutoff TEXT NOT NULL,
                    UNIQUE(device, token)
                );
                CREATE TABLE IF NOT EXISTS couples (
                    id INTEGER PRIMARY KEY,
                    owner INTEGER NOT NULL REFERENCES users(id),
                    photo_seconds INTEGER NOT NULL DEFAULT 10
                        CHECK (photo_seconds IN (5, 10, 30, 60)),
                    together_since TEXT,
                    announced_day TEXT
                );
                CREATE TABLE IF NOT EXISTS couple_members (
                    user_id INTEGER PRIMARY KEY REFERENCES users(id),
                    couple_id INTEGER NOT NULL REFERENCES couples(id)
                );
                CREATE TABLE IF NOT EXISTS fridge_notes (
                    couple_id INTEGER NOT NULL REFERENCES couples(id) ON DELETE CASCADE,
                    recipient INTEGER NOT NULL REFERENCES users(id),
                    sender INTEGER NOT NULL REFERENCES users(id),
                    message TEXT NOT NULL,
                    heart INTEGER NOT NULL,
                    PRIMARY KEY (couple_id, recipient)
                );
                CREATE TABLE IF NOT EXISTS couple_invites (
                    couple_id INTEGER PRIMARY KEY REFERENCES couples(id),
                    digest TEXT NOT NULL,
                    expires INTEGER NOT NULL
                );
            """)
            columns = {row["name"] for row in db.execute("PRAGMA table_info(devices)")}
            for name, kind in (("couple_id", "INTEGER REFERENCES couples(id)"),
                               ("holder", "INTEGER REFERENCES users(id)"),
                               ("key_hash", "TEXT"), ("pending_key", "TEXT")):
                if name not in columns:
                    db.execute(f"ALTER TABLE devices ADD COLUMN {name} {kind}")
            couple.initialize(db)
            link.initialize(db)
            home_shop.initialize(db)
            if db.execute("PRAGMA user_version").fetchone()[0] < SCHEMA_VERSION:
                self.migrate_single_device(db)
                db.execute(f"PRAGMA user_version = {SCHEMA_VERSION}")

    def migrate_single_device(self, db):
        """Turn the single-keychain data (owner, partner, one album) into a couple."""
        tables = {row[0] for row in db.execute("SELECT name FROM sqlite_master WHERE type='table'")}
        db.execute("BEGIN IMMEDIATE")
        for device in db.execute("""
            SELECT code, owner FROM devices WHERE owner IS NOT NULL AND couple_id IS NULL
        """).fetchall():
            code, owner = device["code"], device["owner"]
            partner = None
            if "device_partners" in tables:
                row = db.execute("SELECT partner FROM device_partners WHERE device=? AND owner=?",
                                 (code, owner)).fetchone()
                partner = row["partner"] if row else None
            seconds = DEFAULT_PHOTO_SECONDS
            if "device_display_settings" in tables:
                row = db.execute("""SELECT photo_seconds FROM device_display_settings
                                    WHERE device=? AND owner=?""", (code, owner)).fetchone()
                seconds = row["photo_seconds"] if row else seconds
            couple_id = db.execute("INSERT INTO couples(owner,photo_seconds) VALUES (?,?)",
                                   (owner, seconds)).lastrowid
            for member in {owner, partner} - {None}:
                db.execute("INSERT OR IGNORE INTO couple_members VALUES (?,?)", (member, couple_id))
            # The first keychain was given to the invited partner when there is one.
            db.execute("UPDATE devices SET couple_id=?, holder=? WHERE code=?",
                       (couple_id, partner or owner, code))
            cutoff = db.execute("""SELECT cutoff FROM ownership_resets WHERE device=?
                                   ORDER BY rowid DESC LIMIT 1""", (code,)).fetchone()
            couple.adopt_single_device(db, code, couple_id, int(cutoff["cutoff"]) if cutoff else 0,
                                       "photo_reactions" in tables, partner or owner)
        db.execute("COMMIT")

    # ---------------------------------------------------------------- accounts

    def sign_in(self, email, password, name=None):
        if not isinstance(email, str) or not isinstance(password, str):
            return None, "invalid_fields"
        email = email.strip().casefold()
        try:
            email.encode()
            limit = len(password.encode())
            if isinstance(name, str):
                name.encode()
        except UnicodeError:
            return None, "invalid_fields"
        if len(email) > 254 or not EMAIL.fullmatch(email) or not 10 <= limit <= 128:
            return None, "invalid_fields"

        if name is not None:
            if not isinstance(name, str) or not 1 <= len(name.strip()) <= 24:
                return None, "invalid_fields"
            salt = secrets.token_bytes(16)
            hashed = password_hash(password, salt)
            with self.connect() as db:
                try:
                    user_id = db.execute(
                        "INSERT INTO users(email,name,salt,hash) VALUES (?,?,?,?)",
                        (email, name.strip(), salt, hashed),
                    ).lastrowid
                except sqlite3.IntegrityError:
                    return None, "account_exists"
        else:
            with self.connect() as db:
                user = db.execute("SELECT id,salt,hash FROM users WHERE email=?", (email,)).fetchone()
            hashed = password_hash(password, user["salt"] if user else bytes(16))
            if not user or not hmac.compare_digest(hashed, user["hash"]):
                return None, "wrong_credentials"
            user_id = user["id"]

        token = secrets.token_hex(32)
        now = int(time.time())
        with self.connect() as db:
            db.execute("DELETE FROM sessions WHERE expires<=?", (now,))
            db.execute("INSERT INTO sessions VALUES (?,?,?)", (digest(token), user_id, now + SESSION_TTL))
        return token, None

    def session_user(self, token):
        if not token or not re.fullmatch(r"[0-9a-f]{64}", token):
            return None
        with self.connect() as db:
            return db.execute("""
                SELECT users.id, users.name FROM sessions JOIN users ON users.id=sessions.user_id
                WHERE sessions.digest=? AND sessions.expires>?
            """, (digest(token), int(time.time()))).fetchone()

    def sign_out(self, token):
        if token:
            with self.connect() as db:
                db.execute("DELETE FROM sessions WHERE digest=?", (digest(token),))

    # ----------------------------------------------------------------- couples

    def couple_of(self, user_id):
        """The couple of a user: id, owner, partner id and name, or None."""
        with self.connect() as db:
            row = db.execute("""
                SELECT c.id, c.owner, c.photo_seconds, c.together_since FROM couple_members AS m
                JOIN couples AS c ON c.id=m.couple_id WHERE m.user_id=?
            """, (user_id,)).fetchone()
            if not row:
                return None
            other = db.execute("""
                SELECT users.id, users.name FROM couple_members AS m JOIN users ON users.id=m.user_id
                WHERE m.couple_id=? AND m.user_id<>?
            """, (row["id"], user_id)).fetchone()
        return {"id": row["id"], "owner": row["owner"], "photo_seconds": row["photo_seconds"],
                "together_since": row["together_since"],
                "partner": other["id"] if other else None, "partner_name": other["name"] if other else None}

    def devices_of(self, couple_id):
        with self.connect() as db:
            return [dict(row) for row in db.execute(
                "SELECT code, holder FROM devices WHERE couple_id=? ORDER BY code", (couple_id,))]

    def issue_invite(self, couple_id):
        token = secrets.token_urlsafe(24)
        with self.connect() as db:
            db.execute("""
                INSERT INTO couple_invites(couple_id,digest,expires) VALUES (?,?,?)
                ON CONFLICT(couple_id) DO UPDATE SET digest=excluded.digest,expires=excluded.expires
            """, (couple_id, digest(token), int(time.time()) + 86400))
        return token

    def join_partner(self, user, token):
        """Join the couple behind an invite. The joining person's own keychains,
        photos and dates come along when they had started alone."""
        if not isinstance(token, str) or not re.fullmatch(r"[A-Za-z0-9_-]{32}", token):
            return "invalid_invite"
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            invite = db.execute("SELECT couple_id, expires FROM couple_invites WHERE digest=?",
                                (digest(token),)).fetchone()
            if not invite or invite["expires"] <= int(time.time()):
                db.execute("ROLLBACK")
                return "invalid_invite"
            target = invite["couple_id"]
            members = [row[0] for row in db.execute(
                "SELECT user_id FROM couple_members WHERE couple_id=?", (target,))]
            if user in members:
                db.execute("ROLLBACK")
                return "own_invite"
            if len(members) >= 2:
                db.execute("ROLLBACK")
                return "partner_linked"
            own = db.execute("SELECT couple_id FROM couple_members WHERE user_id=?", (user,)).fetchone()
            if own:
                own = own[0]
                if db.execute("SELECT COUNT(*) FROM couple_members WHERE couple_id=?", (own,)).fetchone()[0] > 1:
                    db.execute("ROLLBACK")
                    return "already_paired"
                devices = db.execute("SELECT COUNT(*) FROM devices WHERE couple_id IN (?,?)",
                                     (own, target)).fetchone()[0]
                if devices > MAX_DEVICES:
                    db.execute("ROLLBACK")
                    return "too_many_devices"
                db.execute("UPDATE devices SET couple_id=? WHERE couple_id=?", (target, own))
                couple.merge(db, own, target)
                db.execute("DELETE FROM couple_members WHERE user_id=?", (user,))
                db.execute("DELETE FROM couple_invites WHERE couple_id=?", (own,))
                db.execute("DELETE FROM couples WHERE id=?", (own,))
            db.execute("INSERT INTO couple_members VALUES (?,?)", (user, target))
            db.execute("DELETE FROM couple_invites WHERE couple_id=?", (target,))
            db.execute("COMMIT")
        return None

    def set_photo_seconds(self, couple_id, seconds):
        with self.connect() as db:
            db.execute("UPDATE couples SET photo_seconds=? WHERE id=?", (seconds, couple_id))

    def set_together_since(self, couple_id, day):
        with self.connect() as db:
            db.execute("UPDATE couples SET together_since=?, announced_day=NULL WHERE id=?", (day, couple_id))

    # ----------------------------------------------------------------- devices

    def authenticate(self, code, key):
        """The couple of an authenticated keychain: (couple_id or None, holder)."""
        if not isinstance(code, str) or not isinstance(key, str) or not key.isascii():
            return False, None, None
        with self.connect() as db:
            row = db.execute("SELECT couple_id, holder, key_hash FROM devices WHERE code=?",
                             (code,)).fetchone()
        if self.legacy_key and code == self.legacy_code:
            ok = hmac.compare_digest(key, self.legacy_key)
        else:
            ok = bool(row and row["key_hash"] and DEVICE_KEY.fullmatch(key)
                      and hmac.compare_digest(digest(key), row["key_hash"]))
        if not ok:
            return False, None, None
        return True, row["couple_id"] if row else None, row["holder"] if row else None

    def pairing_code(self, code, key):
        """Return ("paired", None), ("code", challenge) or (error, None).

        An unpaired keychain gets a code bound to the key it presented. Whoever
        confirms that code in the web app pairs exactly that key."""
        if not DEVICE_CODE.fullmatch(code or ""):
            return "unknown_device", None
        legacy = bool(self.legacy_key) and code == self.legacy_code
        if legacy:
            if not isinstance(key, str) or not key.isascii() or not hmac.compare_digest(key, self.legacy_key):
                return "unauthorized", None
            key_hash = None
        elif isinstance(key, str) and DEVICE_KEY.fullmatch(key):
            key_hash = digest(key)
        else:
            return "unauthorized", None
        now = int(time.time())
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT * FROM devices WHERE code=?", (code,)).fetchone()
            if row and row["couple_id"] is not None:
                same = legacy or (row["key_hash"] and hmac.compare_digest(key_hash, row["key_hash"]))
                db.execute("COMMIT")
                return ("paired", None) if same else ("unauthorized", None)
            challenge_alive = row and row["challenge"] and row["expires"] > now
            if challenge_alive and (legacy or row["pending_key"] == key_hash):
                db.execute("COMMIT")
                return "code", row["challenge"]
            if challenge_alive and not (row["key_hash"] and row["key_hash"] == key_hash):
                # Another key holds a live code for this keychain; let it expire.
                db.execute("COMMIT")
                return "busy", None
            while True:
                challenge = "".join(secrets.choice(PAIR_ALPHABET) for _ in range(8))
                if not db.execute("SELECT 1 FROM devices WHERE challenge=?", (challenge,)).fetchone():
                    break
            db.execute("""
                INSERT INTO devices(code,challenge,expires,pending_key) VALUES (?,?,?,?)
                ON CONFLICT(code) DO UPDATE SET challenge=excluded.challenge, expires=excluded.expires,
                    pending_key=excluded.pending_key
            """, (code, challenge, now + PAIR_TTL, key_hash))
            db.execute("COMMIT")
        return "code", challenge

    def claim(self, user_id, challenge):
        """Pair the keychain showing this code with the user's couple."""
        if not isinstance(challenge, str):
            return "invalid_pair_code", None
        challenge = challenge.upper().replace("-", "").replace(" ", "")
        if len(challenge) != 8 or any(c not in PAIR_ALPHABET for c in challenge):
            return "invalid_pair_code", None
        now = int(time.time())
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT * FROM devices WHERE challenge=? AND expires>?",
                             (challenge, now)).fetchone()
            if not row:
                db.execute("ROLLBACK")
                return "invalid_pair_code", None
            if row["couple_id"] is not None:
                db.execute("ROLLBACK")
                return "device_claimed", None
            member = db.execute("SELECT couple_id FROM couple_members WHERE user_id=?", (user_id,)).fetchone()
            if member:
                couple_id = member[0]
                count = db.execute("SELECT COUNT(*) FROM devices WHERE couple_id=?", (couple_id,)).fetchone()[0]
                if count >= MAX_DEVICES:
                    db.execute("ROLLBACK")
                    return "too_many_devices", None
            else:
                couple_id = db.execute("INSERT INTO couples(owner) VALUES (?)", (user_id,)).lastrowid
                db.execute("INSERT INTO couple_members VALUES (?,?)", (user_id, couple_id))
            db.execute("""
                UPDATE devices SET couple_id=?, holder=?, key_hash=COALESCE(pending_key, key_hash),
                    pending_key=NULL, challenge=NULL, expires=0 WHERE code=?
            """, (couple_id, user_id, row["code"]))
            # A keychain that joins later starts with the album already "delivered";
            # it should not replay every old photo as new.
            couple.mark_all_delivered(db, couple_id, row["code"])
            db.execute("COMMIT")
        return None, row["code"]

    def set_holder(self, couple_id, code, holder):
        with self.connect() as db:
            return db.execute("UPDATE devices SET holder=? WHERE code=? AND couple_id=?",
                              (holder, code, couple_id)).rowcount == 1

    def release(self, couple_id, code):
        """Unpair a keychain from the couple. It shows a new pairing code."""
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            released = db.execute("""UPDATE devices SET couple_id=NULL, holder=NULL, owner=NULL
                                     WHERE code=? AND couple_id=?""", (code, couple_id)).rowcount == 1
            if released:
                db.execute("DELETE FROM device_events WHERE device=?", (code,))
            db.execute("COMMIT")
        return released

    def reset_from_device(self, code, token):
        """The keychain asked to forget its couple (PWR -> Отвязать)."""
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            added = db.execute("""
                INSERT INTO ownership_resets(device,token,cutoff) VALUES (?,?,'0')
                ON CONFLICT(device,token) DO NOTHING
            """, (code, token)).rowcount
            if added:
                db.execute("""UPDATE devices SET couple_id=NULL, holder=NULL, owner=NULL,
                              challenge=NULL, expires=0 WHERE code=?""", (code,))
                db.execute("DELETE FROM device_events WHERE device=?", (code,))
            db.execute("COMMIT")
