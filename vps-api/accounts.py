"""Account sessions and a single-owner device claim."""

import hashlib
import hmac
import re
import secrets
import sqlite3
import time
from contextlib import contextmanager
from pathlib import Path
import couple


SESSION_TTL = 30 * 24 * 60 * 60
PAIR_TTL = 10 * 60
PAIR_ALPHABET = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"
COOKIE_NAME = "__Host-bibi"
DEFAULT_PHOTO_SECONDS = 10
EMAIL = re.compile(r"[^@\s]+@[^@\s]+\.[^@\s]+")


def password_hash(password: str, salt: bytes) -> bytes:
    return hashlib.scrypt(password.encode(), salt=salt, n=2**14, r=8, p=1)


class Accounts:
    def __init__(self, path: Path):
        self.path = path

    @contextmanager
    def connect(self):
        db = sqlite3.connect(self.path, timeout=5, isolation_level=None)
        db.row_factory = sqlite3.Row
        db.execute("PRAGMA foreign_keys = ON")
        try:
            yield db
        finally:
            db.close()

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
                CREATE TABLE IF NOT EXISTS device_display_settings (
                    device TEXT NOT NULL,
                    owner INTEGER NOT NULL REFERENCES users(id),
                    photo_seconds INTEGER NOT NULL CHECK (photo_seconds IN (5, 10, 30, 60)),
                    PRIMARY KEY(device, owner)
                );
                CREATE TABLE IF NOT EXISTS device_partners (
                    device TEXT PRIMARY KEY,
                    owner INTEGER NOT NULL REFERENCES users(id),
                    partner INTEGER NOT NULL REFERENCES users(id)
                );
                CREATE TABLE IF NOT EXISTS partner_invites (
                    device TEXT PRIMARY KEY,
                    owner INTEGER NOT NULL REFERENCES users(id),
                    digest TEXT NOT NULL,
                    expires INTEGER NOT NULL
                );
                CREATE TABLE IF NOT EXISTS photo_reactions (
                    device TEXT NOT NULL,
                    version TEXT NOT NULL,
                    kind TEXT NOT NULL,
                    PRIMARY KEY(device, version)
                );
            """)
            couple.initialize(db)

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
            digest = password_hash(password, salt)
            with self.connect() as db:
                try:
                    user_id = db.execute(
                        "INSERT INTO users(email,name,salt,hash) VALUES (?,?,?,?)",
                        (email, name.strip(), salt, digest),
                    ).lastrowid
                except sqlite3.IntegrityError:
                    return None, "account_exists"
        else:
            with self.connect() as db:
                user = db.execute("SELECT id,salt,hash FROM users WHERE email=?", (email,)).fetchone()
            digest = password_hash(password, user["salt"] if user else bytes(16))
            if not user or not hmac.compare_digest(digest, user["hash"]):
                return None, "wrong_credentials"
            user_id = user["id"]

        token = secrets.token_hex(32)
        now = int(time.time())
        with self.connect() as db:
            db.execute("DELETE FROM sessions WHERE expires<=?", (now,))
            db.execute("INSERT INTO sessions VALUES (?,?,?)",
                       (self.session_digest(token), user_id, now + SESSION_TTL))
        return token, None

    @staticmethod
    def session_digest(token):
        return hashlib.sha256(token.encode()).hexdigest()

    def session_user(self, token):
        if not token or not re.fullmatch(r"[0-9a-f]{64}", token):
            return None
        with self.connect() as db:
            return db.execute("""
                SELECT users.id, users.name FROM sessions JOIN users ON users.id=sessions.user_id
                WHERE sessions.digest=? AND sessions.expires>?
            """, (self.session_digest(token), int(time.time()))).fetchone()

    def sign_out(self, token):
        if token:
            with self.connect() as db:
                db.execute("DELETE FROM sessions WHERE digest=?", (self.session_digest(token),))

    def owner(self, code):
        with self.connect() as db:
            row = db.execute("SELECT owner FROM devices WHERE code=?", (code,)).fetchone()
        return row["owner"] if row else None

    def access(self, device, user_id):
        with self.connect() as db:
            row = db.execute("""
                SELECT d.owner,p.partner FROM devices AS d LEFT JOIN device_partners AS p
                ON p.device=d.code AND p.owner=d.owner WHERE d.code=?
            """, (device,)).fetchone()
        if row and row["owner"] == user_id:
            return "owner"
        if row and row["partner"] == user_id:
            return "partner"
        return None

    def partner_name(self, device):
        with self.connect() as db:
            row = db.execute("""
                SELECT users.name FROM device_partners AS p JOIN users ON users.id=p.partner
                JOIN devices AS d ON d.code=p.device AND d.owner=p.owner WHERE p.device=?
            """, (device,)).fetchone()
        return row["name"] if row else None

    def issue_invite(self, device, owner):
        token = secrets.token_urlsafe(24)
        with self.connect() as db:
            db.execute("""
                INSERT INTO partner_invites(device,owner,digest,expires) VALUES (?,?,?,?)
                ON CONFLICT(device) DO UPDATE SET owner=excluded.owner,digest=excluded.digest,expires=excluded.expires
            """, (device, owner, self.session_digest(token), int(time.time()) + 86400))
        return token

    def join_partner(self, device, user, token):
        if not isinstance(token, str) or not re.fullmatch(r"[A-Za-z0-9_-]{32}", token):
            return "invalid_invite"
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            invite = db.execute("""
                SELECT i.owner, i.digest, i.expires FROM partner_invites AS i
                JOIN devices AS d ON d.code=i.device AND d.owner=i.owner WHERE i.device=?
            """, (device,)).fetchone()
            if not invite or invite["expires"] <= int(time.time()) or not hmac.compare_digest(
                self.session_digest(token), invite["digest"]
            ):
                return "invalid_invite"
            if invite["owner"] == user:
                return "own_invite"
            db.execute("INSERT INTO device_partners(device,owner,partner) VALUES (?,?,?)",
                       (device, invite["owner"], user))
            db.execute("DELETE FROM partner_invites WHERE device=?", (device,))
            db.execute("COMMIT")
        return None

    def react(self, device, version, kind):
        with self.connect() as db:
            db.execute("""
                INSERT INTO photo_reactions(device,version,kind) VALUES (?,?,?)
                ON CONFLICT(device,version) DO UPDATE SET kind=excluded.kind
            """, (device, version, kind))

    def reactions(self, device, versions):
        if not versions:
            return {}
        placeholders = ",".join("?" for _ in versions)
        with self.connect() as db:
            rows = db.execute(f"""
                SELECT version, kind FROM photo_reactions WHERE device=? AND version IN ({placeholders})
            """, (device, *versions)).fetchall()
        return {row["version"]: row["kind"] for row in rows}

    def album_cutoff(self, device):
        with self.connect() as db:
            row = db.execute("""
                SELECT cutoff FROM ownership_resets WHERE device=? ORDER BY rowid DESC LIMIT 1
            """, (device,)).fetchone()
        return int(row["cutoff"]) if row else 0

    def photo_seconds(self, device):
        with self.connect() as db:
            row = db.execute("""
                SELECT s.photo_seconds FROM device_display_settings AS s
                JOIN devices AS d ON d.code=s.device AND d.owner=s.owner WHERE d.code=?
            """, (device,)).fetchone()
        return row["photo_seconds"] if row else DEFAULT_PHOTO_SECONDS

    def set_photo_seconds(self, device, owner, seconds):
        with self.connect() as db:
            db.execute("""
                INSERT INTO device_display_settings(device,owner,photo_seconds) VALUES (?,?,?)
                ON CONFLICT(device,owner) DO UPDATE SET photo_seconds=excluded.photo_seconds
            """, (device, owner, seconds))

    def reset_owner(self, device, token, cutoff):
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            added = db.execute("""
                INSERT INTO ownership_resets(device,token,cutoff) VALUES (?,?,?)
                ON CONFLICT(device,token) DO NOTHING
            """, (device, token, str(cutoff))).rowcount
            if added:
                db.execute("UPDATE devices SET owner=NULL,challenge=NULL,expires=0 WHERE code=?",
                           (device,))
                db.execute("DELETE FROM device_partners WHERE device=?", (device,))
                db.execute("DELETE FROM partner_invites WHERE device=?", (device,))
                db.execute("DELETE FROM device_events WHERE device=?", (device,))
                db.execute("DELETE FROM couple_dates WHERE device=?", (device,))
                db.execute("DELETE FROM couple_care WHERE device=?", (device,))
            db.execute("COMMIT")

    def pairing_code(self, device):
        now = int(time.time())
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT * FROM devices WHERE code=?", (device,)).fetchone()
            if row and row["owner"] is not None:
                result = None
            elif row and row["challenge"] and row["expires"] > now:
                result = row["challenge"]
            else:
                result = "".join(secrets.choice(PAIR_ALPHABET) for _ in range(8))
                db.execute("""
                    INSERT INTO devices(code,challenge,expires) VALUES (?,?,?)
                    ON CONFLICT(code) DO UPDATE SET challenge=excluded.challenge, expires=excluded.expires
                """, (device, result, now + PAIR_TTL))
            db.execute("COMMIT")
        return result

    def claim(self, device, user_id, challenge):
        if not isinstance(challenge, str):
            return "invalid_pair_code"
        challenge = challenge.upper().replace("-", "").replace(" ", "")
        if len(challenge) != 8 or any(c not in PAIR_ALPHABET for c in challenge):
            return "invalid_pair_code"
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT * FROM devices WHERE code=?", (device,)).fetchone()
            if row and row["owner"] == user_id:
                error = None
            elif row and row["owner"] is not None:
                error = "device_claimed"
            elif (not row or row["expires"] <= int(time.time()) or not row["challenge"] or
                  not hmac.compare_digest(challenge, row["challenge"])):
                error = "invalid_pair_code"
            else:
                db.execute("UPDATE devices SET owner=?,challenge=NULL,expires=0 WHERE code=?",
                           (user_id, device))
                error = None
            db.execute("COMMIT")
        return error
