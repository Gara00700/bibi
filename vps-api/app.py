#!/usr/bin/env python3
import hmac
import json
import os
import re
import sqlite3
import tempfile
import threading
import time
from http.cookies import CookieError, SimpleCookie
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlparse
from datetime import datetime
from zoneinfo import ZoneInfo
from accounts import Accounts, COOKIE_NAME, SESSION_TTL
import couple


DEVICE_CODE = os.environ.get("BIBI_DEVICE_CODE", "BIBI-7K2P9")
DEVICE_KEY = os.environ["BIBI_DEVICE_KEY"]
WEB_ORIGIN = os.environ.get(
    "BIBI_WEB_ORIGIN", "https://bibi.89.108.79.42.nip.io",
)
DATA_DIR = Path(os.environ.get("BIBI_DATA_DIR", "/var/lib/bibi-api"))
PHOTO_BYTES = 466 * 466 * 2
PHOTO_PATH = DATA_DIR / "latest.rgb565"
META_PATH = DATA_DIR / "latest.json"
ALBUM_DIR = DATA_DIR / "album"
FIRMWARE_DIR = DATA_DIR / "firmware"
ALBUM_WINDOW = 32
ALBUM_LOCK = threading.Lock()
ACCOUNTS = Accounts(DATA_DIR / "accounts.sqlite3")
AUTH_SLOTS = threading.BoundedSemaphore(4)
REACTIONS = ("heart", "laugh", "think", "angry", "kiss")
DEVICE_HEARTBEAT = 0.0
DEVICE_FIRMWARE = None
# BIBI polls every 5 s while someone is looking at it and every 15 s while the
# screen sleeps. Allow two missed polls before the web app shows it offline.
ONLINE_WINDOW = 45


def album_versions() -> list[int]:
    return sorted(
        int(path.stem) for path in ALBUM_DIR.glob("*.rgb565")
        if path.stem.isascii() and path.stem.isdecimal()
    )


def active_album(include_scheduled=False) -> list[int]:
    cutoff = ACCOUNTS.album_cutoff(DEVICE_CODE)
    versions = [version for version in album_versions() if version > cutoff]
    if include_scheduled:
        return versions
    with ACCOUNTS.connect() as db:
        locked = {row[0] for row in db.execute("SELECT version FROM moment_details WHERE unlock_at>?",
                                              (int(time.time()),))}
    return [version for version in versions if str(version) not in locked]


def firmware_release():
    """Return the published firmware build, its size and file, or None."""
    try:
        manifest = json.loads((FIRMWARE_DIR / "manifest.json").read_text())
        build, size, name = manifest["build"], manifest["size"], manifest["file"]
        if (type(build) is not int or not 0 < build < 2**31 or type(size) is not int
                or not isinstance(name, str) or not re.fullmatch(r"bibi-[0-9]+\.bin", name)):
            return None
        path = FIRMWARE_DIR / name
        if path.stat().st_size != size:
            return None
    except (OSError, ValueError, KeyError, TypeError):
        return None
    return build, size, path


def today():
    return datetime.now(ZoneInfo("Europe/Moscow")).date().isoformat()


def import_latest() -> None:
    if not PHOTO_PATH.exists():
        return
    try:
        version = int(json.loads(META_PATH.read_text())["version"])
        if not 0 < version < 2**64:
            raise ValueError("invalid version")
    except (OSError, ValueError, KeyError, TypeError):
        version = PHOTO_PATH.stat().st_mtime_ns
    destination = ALBUM_DIR / f"{version}.rgb565"
    if not destination.exists():
        os.link(PHOTO_PATH, destination)


def save_photo(body: bytes, reply=None, unlock_at=0) -> int:
    floor = max(max(album_versions(), default=0), ACCOUNTS.album_cutoff(DEVICE_CODE))
    with ACCOUNTS.connect() as db:
        last = db.execute("SELECT version FROM moment_details ORDER BY length(version) DESC, version DESC LIMIT 1").fetchone()
    if last:
        floor = max(floor, int(last[0]))
    version = max(time.time_ns(), floor + 1)
    fd, temp_name = tempfile.mkstemp(prefix=".incoming-", dir=ALBUM_DIR)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(body)
            stream.flush()
            os.fsync(stream.fileno())
        with ACCOUNTS.connect() as db:
            # Publish metadata before the file. Even if the process stops
            # between the two, a surprise cannot be exposed as an ordinary photo.
            db.execute("INSERT INTO moment_details(version,reply_to,unlock_at) VALUES (?,?,?)",
                       (str(version), reply, unlock_at))
            try:
                os.replace(temp_name, ALBUM_DIR / f"{version}.rgb565")
            except OSError:
                db.execute("DELETE FROM moment_details WHERE version=?", (str(version),))
                raise
    finally:
        Path(temp_name).unlink(missing_ok=True)
    return version


def same_secret(value: str | None, expected: str) -> bool:
    return bool(value) and value.isascii() and hmac.compare_digest(value, expected)


class Handler(BaseHTTPRequestHandler):
    server_version = "BIBI-API/1.0"

    def log_message(self, fmt, *args):
        print(f"{self.address_string()} - {fmt % args}", flush=True)

    def finish_response(self, status: int, body: bytes, content_type: str, cookie=None):
        self.send_response(status)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        if cookie is not None:
            lifetime = SESSION_TTL if cookie else 0
            self.send_header("Set-Cookie", f"{COOKIE_NAME}={cookie}; Path=/; Max-Age={lifetime}; Secure; HttpOnly; SameSite=Lax")
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    def json_response(self, status: int, payload: dict, cookie=None):
        body = json.dumps(payload, ensure_ascii=False, separators=(",", ":")).encode()
        self.finish_response(status, body, "application/json; charset=utf-8", cookie)

    def error(self, status, reason):
        self.json_response(status, {"ok": False, "error": reason})

    def authorized_device(self) -> bool:
        return same_secret(self.headers.get("X-BIBI-Device-Key"), DEVICE_KEY)

    def session_token(self):
        cookie = SimpleCookie()
        try:
            cookie.load(self.headers.get("Cookie", ""))
        except CookieError:
            return None
        return cookie[COOKIE_NAME].value if COOKIE_NAME in cookie else None

    def session_access(self):
        user = ACCOUNTS.session_user(self.session_token())
        return ACCOUNTS.access(DEVICE_CODE, user["id"]) if user else None

    def session_data(self, user):
        access = ACCOUNTS.access(DEVICE_CODE, user["id"]) if user else None
        return {"name": user["name"] if user else None,
                "paired": bool(access), "canManageDevice": access == "owner"}

    def status(self):
        versions = active_album()
        payload = {"ok": True, "code": DEVICE_CODE, "hasPhoto": bool(versions),
                   "photoDisplaySeconds": ACCOUNTS.photo_seconds(DEVICE_CODE),
                   "online": DEVICE_HEARTBEAT > 0 and time.monotonic() - DEVICE_HEARTBEAT < ONLINE_WINDOW,
                   "firmware": DEVICE_FIRMWARE}
        if versions:
            version = str(versions[-1])
            with ACCOUNTS.connect() as db:
                details = couple.photo_details(db, [version]).get(version)
            payload.update(version=version, bytes=PHOTO_BYTES,
                           delivered=bool(details.get("delivered_at")) if details else None)
        self.json_response(200, payload)

    def valid_device_path(self, suffix: str) -> bool:
        return urlparse(self.path).path == f"/api/devices/{DEVICE_CODE}/{suffix}"

    def do_GET(self):
        path = urlparse(self.path).path
        if path == "/health":
            self.json_response(200, {"ok": True})
            return
        if path == "/app-api/session":
            user = ACCOUNTS.session_user(self.session_token())
            self.json_response(200, self.session_data(user))
            return
        web_prefix = f"/app-api/devices/{DEVICE_CODE}/"
        if path.startswith(web_prefix):
            with ALBUM_LOCK:
                self.web_media(path.removeprefix(web_prefix))
            return
        if self.valid_device_path("firmware") or self.valid_device_path("firmware.bin"):
            self.firmware(path.endswith(".bin"))
            return
        if self.valid_device_path("pairing"):
            if not self.authorized_device():
                self.error(401, "unauthorized")
                return
            code = ACCOUNTS.pairing_code(DEVICE_CODE)
            body = f"PAIR {code}\n" if code else "PAIRED\n"
            self.finish_response(200, body.encode("ascii"), "text/plain; charset=ascii")
            return
        with ALBUM_LOCK:
            self.device_media(path)

    def firmware(self, binary):
        # Devices waiting for activation may need a fix too, so only the
        # device key is required here, not a paired owner.
        if not self.authorized_device():
            self.error(401, "unauthorized")
            return
        release = firmware_release()
        if not binary:
            body = f"FIRMWARE {release[0]} {release[1]}\n" if release else "NONE\n"
            self.finish_response(200, body.encode("ascii"), "text/plain; charset=ascii")
        elif not release:
            self.error(404, "no_firmware")
        else:
            self.finish_response(200, release[2].read_bytes(), "application/octet-stream")

    def device_media(self, path):
        global DEVICE_HEARTBEAT, DEVICE_FIRMWARE
        if self.valid_device_path("status"):
            if not self.can_read_device():
                return
            self.status()
            return
        if self.valid_device_path("album"):
            if not self.can_read_device():
                return
            DEVICE_HEARTBEAT = time.monotonic()
            build = self.headers.get("X-BIBI-Firmware", "")
            if build.isascii() and build.isdecimal() and len(build) <= 9:
                DEVICE_FIRMWARE = int(build)
            album = active_album()
            body = "".join(f"{version}\n" for version in album[-ALBUM_WINDOW:])
            query = urlparse(self.path).query
            if query in ("display=1", "display=2", "display=3"):
                body = f"SHOW {ACCOUNTS.photo_seconds(DEVICE_CODE)}\n" + body
            if query in ("display=2", "display=3"):
                cutoff = str(ACCOUNTS.album_cutoff(DEVICE_CODE))
                available = {str(version) for version in album}
                present = {str(version) for version in album_versions()}
                with ACCOUNTS.connect() as db:
                    pending, count, days = couple.device_state(db, DEVICE_CODE, cutoff, available, present)
                    if query == "display=3":
                        body = f"NEXT {couple.next_delivery(db, available)}\n" + body
                if pending:
                    event = f'{pending["id"]} {pending["kind"]} {pending["photo"] or 0}'
                else:
                    event = "0 none 0"
                body = f"PAIR {count} {days} {event}\n" + body
            self.finish_response(200, body.encode("ascii"), "text/plain; charset=ascii")
            return
        photo_prefix = f"/api/devices/{DEVICE_CODE}/photo/"
        if self.valid_device_path("photo") or path.startswith(photo_prefix):
            if not self.can_read_device():
                return
            if path.startswith(photo_prefix):
                version = path[len(photo_prefix):]
                if not (version.isascii() and version.isdecimal() and len(version) <= 20):
                    self.json_response(404, {"ok": False, "error": "no_photo"})
                    return
                if not self.photo_exists(version):
                    self.error(404, "no_photo")
                    return
            else:
                versions = active_album()
                version = str(versions[-1]) if versions else ""
            try:
                body = (ALBUM_DIR / f"{version}.rgb565").read_bytes()
            except FileNotFoundError:
                self.json_response(404, {"ok": False, "error": "no_photo"})
                return
            self.finish_response(200, body, "application/x-bibi-rgb565")
            return
        self.json_response(404, {"ok": False, "error": "not_found"})

    def web_media(self, path):
        access = self.session_access()
        if not access:
            self.error(403, "pairing_required")
        elif path == "status":
            self.status()
        elif path == "partner":
            self.json_response(200, {"name": ACCOUNTS.partner_name(DEVICE_CODE) if access == "owner" else None})
        elif path == "moments":
            versions = [str(version) for version in reversed(active_album(True)[-ALBUM_WINDOW:])]
            reactions = ACCOUNTS.reactions(DEVICE_CODE, versions)
            with ACCOUNTS.connect() as db:
                details = couple.photo_details(db, versions)
            now = time.time()
            self.json_response(200, {"photos": [
                {"version": version, "reaction": reactions.get(version), "replyTo": row.get("reply_to"),
                 "unlockAt": row.get("unlock_at") or None, "locked": row.get("unlock_at", 0) > now,
                 "delivered": bool(row.get("delivered_at")) if row else None}
                for version in versions for row in (details.get(version, {}),)
            ]})
        elif path == "together":
            with ACCOUNTS.connect() as db:
                self.json_response(200, {"care": couple.care_summary(db, DEVICE_CODE, today()),
                                         "dates": couple.dates(db, DEVICE_CODE)})
        elif path.startswith("photo/"):
            version = path.removeprefix("photo/")
            if not self.photo_exists(version):
                self.error(404, "no_photo")
                return
            self.finish_response(200, (ALBUM_DIR / f"{version}.rgb565").read_bytes(),
                                 "application/x-bibi-rgb565")
        else:
            self.error(404, "not_found")

    def photo_exists(self, version):
        if (not isinstance(version, str) or not re.fullmatch(r"[1-9][0-9]{0,19}", version)
                or int(version) <= ACCOUNTS.album_cutoff(DEVICE_CODE)
                or not (ALBUM_DIR / f"{version}.rgb565").is_file()):
            return False
        with ACCOUNTS.connect() as db:
            row = db.execute("SELECT unlock_at FROM moment_details WHERE version=?", (version,)).fetchone()
        return not row or row[0] <= int(time.time())

    def can_read_device(self):
        if not self.authorized_device():
            self.error(401, "unauthorized")
        elif not ACCOUNTS.owner(DEVICE_CODE):
            self.error(403, "pairing_required")
        else:
            return True
        return False

    def read_json(self):
        try:
            length = int(self.headers.get("Content-Length", "-1"))
            if not 0 < length <= 4096 or self.headers.get("Content-Type") != "application/json":
                return None
            data = json.loads(self.rfile.read(length))
            return data if isinstance(data, dict) else None
        except (ValueError, UnicodeError):
            return None

    def do_POST(self):
        path = urlparse(self.path).path
        if self.valid_device_path("reset"):
            self.reset_device()
            return
        reaction_prefix = f"/api/devices/{DEVICE_CODE}/reaction/"
        if path.startswith(reaction_prefix):
            self.react_to_photo(path.removeprefix(reaction_prefix))
            return
        for kind in ("delivered", "seen"):
            prefix = f"/api/devices/{DEVICE_CODE}/{kind}/"
            if path.startswith(prefix):
                self.acknowledge(kind, path.removeprefix(prefix))
                return
        if not path.startswith("/app-api/"):
            self.error(404, "not_found")
            return
        if self.headers.get("Origin") != WEB_ORIGIN:
            self.error(403, "invalid_origin")
            return
        if path == "/app-api/logout":
            ACCOUNTS.sign_out(self.session_token())
            self.json_response(200, {"ok": True}, "")
            return
        if path in ("/app-api/register", "/app-api/login", "/app-api/pair"):
            self.account_action(path)
            return
        if path == f"/app-api/devices/{DEVICE_CODE}/display":
            self.set_display()
            return
        if path in ("/app-api/invite", "/app-api/join"):
            self.partner_action(path)
            return
        if path == f"/app-api/devices/{DEVICE_CODE}/together":
            self.together()
            return
        if path != f"/app-api/devices/{DEVICE_CODE}/photo":
            self.error(404, "not_found")
            return
        if not self.session_access():
            self.error(403, "pairing_required")
            return
        if self.headers.get("Content-Type") != "application/x-bibi-rgb565":
            self.error(415, "invalid_image_type")
            return
        try:
            length = int(self.headers.get("Content-Length", "-1"))
        except ValueError:
            length = -1
        if length != PHOTO_BYTES:
            self.json_response(
                400,
                {"ok": False, "error": "invalid_size", "expected": PHOTO_BYTES},
            )
            return
        body = self.rfile.read(length)
        if len(body) != PHOTO_BYTES:
            self.json_response(400, {"ok": False, "error": "incomplete_upload"})
            return
        with ALBUM_LOCK:
            if not self.session_access():
                self.error(403, "pairing_required")
                return
            reply = self.headers.get("X-BIBI-Reply")
            unlock = self.headers.get("X-BIBI-Unlock", "0")
            now = int(time.time())
            if (reply and not self.photo_exists(reply)) or not re.fullmatch(r"[0-9]{1,10}", unlock):
                self.error(400, "invalid_moment")
                return
            unlock_at = int(unlock)
            if unlock_at and not now < unlock_at <= now + 366 * 86400:
                self.error(400, "invalid_moment")
                return
            try:
                version = save_photo(body, reply, unlock_at)
            except (OSError, sqlite3.Error) as error:
                self.log_error("Could not store the uploaded photo (%s)", type(error).__name__)
                self.error(503, "storage_error")
                return
        self.json_response(200, {"ok": True, "version": str(version), "bytes": PHOTO_BYTES})

    def acknowledge(self, kind, value):
        with ALBUM_LOCK:
            if not self.can_read_device():
                return
            if not re.fullmatch(r"[1-9][0-9]{0,19}", value):
                self.error(400, "invalid_ack")
                return
            with ACCOUNTS.connect() as db:
                if kind == "seen":
                    db.execute("DELETE FROM device_events WHERE device=? AND CAST(id AS TEXT)=?",
                               (DEVICE_CODE, value))
                elif self.photo_exists(value):
                    db.execute("""
                        INSERT INTO moment_details(version,delivered_at) VALUES (?,?)
                        ON CONFLICT(version) DO UPDATE SET delivered_at=COALESCE(delivered_at,excluded.delivered_at)
                    """, (value, int(time.time())))
        self.finish_response(200, b"OK\n", "text/plain; charset=ascii")

    def together(self):
        user = ACCOUNTS.session_user(self.session_token())
        data = self.read_json()
        if not data or not user:
            self.error(403, "pairing_required")
            return
        with ALBUM_LOCK:
            if not ACCOUNTS.access(DEVICE_CODE, user["id"]):
                self.error(403, "pairing_required")
                return
            action = data.get("action")
            with ACCOUNTS.connect() as db:
                if action in ("feed", "play"):
                    result = {"care": couple.care(db, DEVICE_CODE, user["id"], action, today())}
                elif action == "heart":
                    count = db.execute("SELECT COUNT(*) FROM device_events WHERE device=? AND seen=0",
                                       (DEVICE_CODE,)).fetchone()[0]
                    if count >= 32:
                        self.error(429, "try_later")
                        return
                    couple.event(db, DEVICE_CODE, "heart")
                    result = {}
                elif action == "date":
                    title, starts, photo = data.get("title"), data.get("starts"), data.get("photo")
                    if (not isinstance(title, str) or not 1 <= len(title.strip()) <= 38
                            or any(0xD800 <= ord(c) <= 0xDFFF for c in title)
                            or type(starts) is not int or not int(time.time()) - 86400 < starts < time.time() + 3650 * 86400
                            or (photo and not self.photo_exists(photo)) or len(couple.dates(db, DEVICE_CODE)) >= 8):
                        self.error(400, "invalid_date")
                        return
                    db.execute("INSERT INTO couple_dates(device,title,starts,photo) VALUES (?,?,?,?)",
                               (DEVICE_CODE, title.strip(), starts, photo or None))
                    result = {"dates": couple.dates(db, DEVICE_CODE)}
                elif action == "remove_date" and type(data.get("id")) is int:
                    if not 0 < data["id"] < 2**63:
                        self.error(400, "invalid_date")
                        return
                    db.execute("BEGIN IMMEDIATE")
                    db.execute("DELETE FROM couple_dates WHERE device=? AND id=?", (DEVICE_CODE, data["id"]))
                    db.execute("DELETE FROM device_events WHERE device=? AND date_id=?", (DEVICE_CODE, data["id"]))
                    db.execute("COMMIT")
                    result = {"dates": couple.dates(db, DEVICE_CODE)}
                else:
                    self.error(400, "invalid_action")
                    return
        self.json_response(200, {"ok": True, **result})

    def react_to_photo(self, target):
        version, _, kind = target.partition("/")
        with ALBUM_LOCK:
            if not self.can_read_device():
                return
            if kind not in REACTIONS or not self.photo_exists(version):
                self.error(400, "invalid_reaction")
                return
            ACCOUNTS.react(DEVICE_CODE, version, kind)
        self.finish_response(200, b"SENT\n", "text/plain; charset=ascii")

    def partner_action(self, path):
        user = ACCOUNTS.session_user(self.session_token())
        if not user:
            self.error(401, "login_required")
            return
        data = self.read_json() if path == "/app-api/join" else None
        with ALBUM_LOCK:
            if path == "/app-api/invite":
                if user["id"] != ACCOUNTS.owner(DEVICE_CODE):
                    self.error(403, "pairing_required")
                elif ACCOUNTS.partner_name(DEVICE_CODE) is not None:
                    self.error(409, "partner_linked")
                else:
                    self.json_response(200, {"token": ACCOUNTS.issue_invite(DEVICE_CODE, user["id"])})
                return
            issue = ACCOUNTS.join_partner(DEVICE_CODE, user["id"], data.get("token") if data else None)
            if issue:
                self.error(400, issue)
            else:
                self.json_response(200, self.session_data(user))

    def set_display(self):
        user = ACCOUNTS.session_user(self.session_token())
        if not user:
            self.error(403, "pairing_required")
            return
        data = self.read_json()
        seconds = data.get("photoDisplaySeconds") if data else None
        with ALBUM_LOCK:
            if user["id"] != ACCOUNTS.owner(DEVICE_CODE):
                self.error(403, "pairing_required")
                return
            if type(seconds) is not int or seconds not in (5, 10, 30, 60):
                self.error(400, "invalid_duration")
                return
            ACCOUNTS.set_photo_seconds(DEVICE_CODE, user["id"], seconds)
        self.json_response(200, {"ok": True, "photoDisplaySeconds": seconds})

    def reset_device(self):
        if not self.authorized_device():
            self.error(401, "unauthorized")
            return
        token = self.headers.get("X-BIBI-Reset", "")
        if not re.fullmatch(r"[a-f0-9]{32}", token):
            self.error(400, "invalid_reset")
            return
        with ALBUM_LOCK:
            cutoff = max(max(album_versions(), default=0), ACCOUNTS.album_cutoff(DEVICE_CODE))
            ACCOUNTS.reset_owner(DEVICE_CODE, token, cutoff)
        self.finish_response(200, b"RESET\n", "text/plain; charset=ascii")

    def account_action(self, path):
        data = self.read_json()
        if data is None:
            self.error(400, "invalid_fields")
            return
        if path == "/app-api/pair":
            user = ACCOUNTS.session_user(self.session_token())
            if not user:
                self.error(401, "login_required")
                return
            issue = ACCOUNTS.claim(DEVICE_CODE, user["id"], data.get("code"))
            if issue:
                self.error(409 if issue == "device_claimed" else 400, issue)
                return
            self.json_response(200, {"ok": True, **self.session_data(user)})
            return

        if not AUTH_SLOTS.acquire(blocking=False):
            self.error(429, "try_later")
            return
        try:
            name = data.get("name", "") if path == "/app-api/register" else None
            if path == "/app-api/register" and not isinstance(name, str):
                self.error(400, "invalid_fields")
                return
            token, issue = ACCOUNTS.sign_in(data.get("email"), data.get("password"), name)
        finally:
            AUTH_SLOTS.release()
        if issue:
            code = {"account_exists": 409, "wrong_credentials": 401}.get(issue, 400)
            self.error(code, issue)
            return
        user = ACCOUNTS.session_user(token)
        self.json_response(200, {"ok": True, **self.session_data(user)}, token)


if __name__ == "__main__":
    ALBUM_DIR.mkdir(parents=True, exist_ok=True)
    for incomplete in ALBUM_DIR.glob(".incoming-*"):
        if incomplete.is_file():
            incomplete.unlink(missing_ok=True)
    import_latest()
    ACCOUNTS.initialize()
    server = ThreadingHTTPServer(("127.0.0.1", 8787), Handler)
    server.serve_forever()
