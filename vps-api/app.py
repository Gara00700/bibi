#!/usr/bin/env python3
import hmac
import json
import os
import re
import tempfile
import threading
import time
from http.cookies import CookieError, SimpleCookie
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlparse
from accounts import Accounts, COOKIE_NAME, SESSION_TTL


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
ALBUM_WINDOW = 32
ALBUM_LOCK = threading.Lock()
ACCOUNTS = Accounts(DATA_DIR / "accounts.sqlite3")
AUTH_SLOTS = threading.BoundedSemaphore(4)
REACTIONS = ("heart", "laugh", "think", "angry", "kiss")


def album_versions() -> list[int]:
    return sorted(
        int(path.stem) for path in ALBUM_DIR.glob("*.rgb565")
        if path.stem.isascii() and path.stem.isdecimal()
    )


def active_album() -> list[int]:
    cutoff = ACCOUNTS.album_cutoff(DEVICE_CODE)
    return [version for version in album_versions() if version > cutoff]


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


def save_photo(body: bytes) -> int:
    floor = max(max(album_versions(), default=0), ACCOUNTS.album_cutoff(DEVICE_CODE))
    version = max(time.time_ns(), floor + 1)
    fd, temp_name = tempfile.mkstemp(prefix=".incoming-", dir=ALBUM_DIR)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(body)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temp_name, ALBUM_DIR / f"{version}.rgb565")
    finally:
        Path(temp_name).unlink(missing_ok=True)
    return version


def same_secret(value: str | None, expected: str) -> bool:
    return bool(value) and hmac.compare_digest(value, expected)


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
                   "photoDisplaySeconds": ACCOUNTS.photo_seconds(DEVICE_CODE)}
        if versions:
            payload.update(version=str(versions[-1]), bytes=PHOTO_BYTES)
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

    def device_media(self, path):
        if self.valid_device_path("status"):
            if not self.can_read_device():
                return
            self.status()
            return
        if self.valid_device_path("album"):
            if not self.can_read_device():
                return
            body = "".join(f"{version}\n" for version in active_album()[-ALBUM_WINDOW:])
            if urlparse(self.path).query == "display=1":
                body = f"SHOW {ACCOUNTS.photo_seconds(DEVICE_CODE)}\n" + body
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
                if int(version) <= ACCOUNTS.album_cutoff(DEVICE_CODE):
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
            versions = [str(version) for version in reversed(active_album()[-ALBUM_WINDOW:])]
            reactions = ACCOUNTS.reactions(DEVICE_CODE, versions)
            self.json_response(200, {"photos": [{"version": version, "reaction": reactions.get(version)}
                                                for version in versions]})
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
        return (re.fullmatch(r"[1-9][0-9]{0,19}", version) is not None
                and int(version) > ACCOUNTS.album_cutoff(DEVICE_CODE)
                and (ALBUM_DIR / f"{version}.rgb565").is_file())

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
            version = save_photo(body)
        self.json_response(200, {"ok": True, "version": str(version), "bytes": PHOTO_BYTES})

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
