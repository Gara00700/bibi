#!/usr/bin/env python3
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
from datetime import date as Date, datetime
from zoneinfo import ZoneInfo
from accounts import Accounts, COOKIE_NAME, SESSION_TTL
import couple
import drawing
import pets


# The first BIBI was built with one shared key. It keeps working until it is
# reflashed with firmware that generates its own key.
LEGACY_CODE = os.environ.get("BIBI_DEVICE_CODE", "BIBI-7K2P9")
LEGACY_KEY = os.environ.get("BIBI_DEVICE_KEY") or None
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
ACCOUNTS = Accounts(DATA_DIR / "accounts.sqlite3", LEGACY_CODE, LEGACY_KEY)
AUTH_SLOTS = threading.BoundedSemaphore(4)
REACTIONS = ("heart", "laugh", "think", "angry", "kiss")
# code -> (time.monotonic() of the last album poll, firmware build or None)
DEVICE_SEEN = {}
# BIBI polls every 5 s while someone is looking at it and every 15 s while the
# screen sleeps. Allow two missed polls before the web app shows it offline.
ONLINE_WINDOW = 45
DEVICE_PATH = re.compile(r"/api/devices/([^/]+)/(.+)")
VERSION = re.compile(r"[1-9][0-9]{0,19}")
SMALL = re.compile(r"0|[1-9][0-9]{0,9}")
THUMB_SIDE = 116  # every 4th pixel of the 466 px photo
THUMBS = {}       # version -> RGB565 bytes, a small cache for the album grid


def album_versions() -> list[int]:
    return sorted(
        int(path.stem) for path in ALBUM_DIR.glob("*.rgb565")
        if path.stem.isascii() and path.stem.isdecimal()
    )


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


def adopt_legacy_files() -> None:
    """Album files without metadata belong to the first keychain's couple."""
    with ACCOUNTS.connect() as db:
        row = db.execute("SELECT couple_id FROM devices WHERE code=?", (LEGACY_CODE,)).fetchone()
        if not row or row[0] is None:
            return
        cutoff = db.execute("""SELECT cutoff FROM ownership_resets WHERE device=?
                               ORDER BY rowid DESC LIMIT 1""", (LEGACY_CODE,)).fetchone()
        cutoff = int(cutoff[0]) if cutoff else 0
        db.execute("BEGIN IMMEDIATE")
        couple.adopt_files(db, row[0], [v for v in album_versions() if v > cutoff])
        db.execute("COMMIT")


def save_photo(body: bytes, couple_id, sender, reply=None, unlock_at=0) -> int:
    floor = max(album_versions(), default=0)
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
            couple.add_photo(db, version, couple_id, sender, reply, unlock_at)
            try:
                os.replace(temp_name, ALBUM_DIR / f"{version}.rgb565")
            except OSError:
                db.execute("DELETE FROM moment_details WHERE version=?", (str(version),))
                raise
    finally:
        Path(temp_name).unlink(missing_ok=True)
    return version


def couple_album(couple_id, include_scheduled=False):
    present = set(album_versions())
    with ACCOUNTS.connect() as db:
        versions = couple.album(db, couple_id, int(time.time()), include_scheduled)
    return [version for version in versions if version in present]


def thumbnail(version):
    """Every fourth pixel of a photo: 116 x 116 RGB565 for the album grid."""
    cached = THUMBS.get(version)
    if cached:
        return cached
    source = (ALBUM_DIR / f"{version}.rgb565").read_bytes()
    out = bytearray(THUMB_SIDE * THUMB_SIDE * 2)
    view = memoryview(source)
    for y in range(THUMB_SIDE):
        row = (y * 4 + 2) * 466
        line = view[row * 2:(row + 466) * 2]
        start = y * THUMB_SIDE * 2
        for x in range(THUMB_SIDE):
            pixel = (x * 4 + 2) * 2
            out[start + x * 2:start + x * 2 + 2] = line[pixel:pixel + 2]
    if len(THUMBS) >= 96:
        THUMBS.pop(next(iter(THUMBS)))
    THUMBS[version] = bytes(out)
    return THUMBS[version]


def device_online(code):
    seen = DEVICE_SEEN.get(code)
    return bool(seen) and time.monotonic() - seen[0] < ONLINE_WINDOW


class Handler(BaseHTTPRequestHandler):
    server_version = "BIBI-API/2.0"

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

    def text(self, body: str):
        self.finish_response(200, body.encode("ascii"), "text/plain; charset=ascii")

    def error(self, status, reason):
        self.json_response(status, {"ok": False, "error": reason})

    def session_token(self):
        cookie = SimpleCookie()
        try:
            cookie.load(self.headers.get("Cookie", ""))
        except CookieError:
            return None
        return cookie[COOKIE_NAME].value if COOKIE_NAME in cookie else None

    def read_json(self):
        try:
            length = int(self.headers.get("Content-Length", "-1"))
            if not 0 < length <= 4096 or self.headers.get("Content-Type") != "application/json":
                return None
            data = json.loads(self.rfile.read(length))
            return data if isinstance(data, dict) else None
        except (ValueError, UnicodeError):
            return None

    # ------------------------------------------------------------- web session

    def web_user(self):
        """(user, couple) of the signed-in person; couple may be None."""
        user = ACCOUNTS.session_user(self.session_token())
        return (user, ACCOUNTS.couple_of(user["id"])) if user else (None, None)

    def session_data(self, user):
        info = ACCOUNTS.couple_of(user["id"]) if user else None
        devices = ACCOUNTS.devices_of(info["id"]) if info else []
        return {"name": user["name"] if user else None,
                "paired": bool(devices),
                "canManageDevice": bool(devices),
                "canInvite": bool(info) and info["partner"] is None,
                "partnerName": info["partner_name"] if info else None}

    @staticmethod
    def holder_label(holder, user_id):
        return None if holder is None else "me" if holder == user_id else "partner"

    def status(self, user, info):
        versions = couple_album(info["id"])
        devices = ACCOUNTS.devices_of(info["id"])
        payload = {"ok": True, "hasPhoto": bool(versions), "photoDisplaySeconds": info["photo_seconds"],
                   "online": any(device_online(d["code"]) for d in devices),
                   "devices": [{"code": d["code"], "holder": self.holder_label(d["holder"], user["id"]),
                                "online": device_online(d["code"]),
                                "firmware": DEVICE_SEEN.get(d["code"], (0, None))[1]} for d in devices]}
        if versions:
            version = str(versions[-1])
            with ACCOUNTS.connect() as db:
                details = couple.photo_details(db, info["id"], [version], user["id"]).get(version)
            payload.update(version=version, bytes=PHOTO_BYTES,
                           delivered=details["delivered"] if details else None)
        self.json_response(200, payload)

    def web_get(self, path):
        user, info = self.web_user()
        if not info or not ACCOUNTS.devices_of(info["id"]):
            self.error(403, "pairing_required")
            return
        if path == "status":
            self.status(user, info)
        elif path == "partner":
            self.json_response(200, {"name": info["partner_name"]})
        elif path == "moments":
            versions = [str(v) for v in reversed(couple_album(info["id"], True)[-ALBUM_WINDOW:])]
            with ACCOUNTS.connect() as db:
                details = couple.photo_details(db, info["id"], versions, user["id"])
            now = time.time()
            photos = []
            for version in versions:
                row = details.get(version, {})
                reactions = row.get("reactions", {})
                sender = row.get("sender")
                others = [kind for person, kind in reactions.items() if person != sender]
                photos.append({
                    "version": version, "sender": self.holder_label(sender, user["id"]),
                    "reaction": others[0] if others else None,
                    "myReaction": reactions.get(user["id"]),
                    "partnerReaction": reactions.get(info["partner"]) if info["partner"] else None,
                    "replyTo": row.get("reply_to"), "unlockAt": row.get("unlock_at") or None,
                    "locked": (row.get("unlock_at") or 0) > now, "delivered": row.get("delivered"),
                })
            self.json_response(200, {"photos": photos})
        elif path == "together":
            day = today()
            with ACCOUNTS.connect() as db:
                self.json_response(200, {
                    "care": couple.care_summary(db, info["id"], day), "dates": couple.dates(db, info["id"]),
                    "togetherSince": info["together_since"],
                    "togetherDays": couple.together_days(info["together_since"], day)})
        elif path == "pets":
            with ACCOUNTS.connect() as db:
                self.json_response(200, pets.web_summary(db, info["id"], user["id"], today(), info["partner"]))
        elif path.startswith(("photo/", "thumb/")):
            kind, _, version = path.partition("/")
            if not self.photo_visible(info["id"], version):
                self.error(404, "no_photo")
                return
            body = thumbnail(version) if kind == "thumb" else (ALBUM_DIR / f"{version}.rgb565").read_bytes()
            self.finish_response(200, body, "application/x-bibi-rgb565")
        else:
            self.error(404, "not_found")

    def photo_visible(self, couple_id, version):
        if not isinstance(version, str) or not VERSION.fullmatch(version):
            return False
        if not (ALBUM_DIR / f"{version}.rgb565").is_file():
            return False
        with ACCOUNTS.connect() as db:
            row = couple.photo_row(db, version)
        return bool(row) and row["couple_id"] == couple_id and row["unlock_at"] <= int(time.time())

    # ----------------------------------------------------------------- devices

    def device_get(self, code, action):
        key = self.headers.get("X-BIBI-Device-Key", "")
        if action == "pairing":
            result, challenge = ACCOUNTS.pairing_code(code, key)
            if result == "paired":
                self.text("PAIRED\n")
            elif result == "code":
                self.text(f"PAIR {challenge}\n")
            else:
                self.error({"unknown_device": 404, "busy": 409}.get(result, 401), result)
            return
        ok, couple_id, holder = ACCOUNTS.authenticate(code, key)
        if not ok:
            self.error(401, "unauthorized")
            return
        if action in ("firmware", "firmware.bin"):
            # Keychains waiting for activation may need a fix too.
            self.firmware(action.endswith(".bin"))
            return
        if couple_id is None:
            self.error(403, "pairing_required")
            return
        if action == "album":
            with ALBUM_LOCK:
                self.device_album(code, couple_id, holder)
        elif action == "pet/family":
            query = urlparse(self.path).query
            after = query.removeprefix("after=") if query.startswith("after=") else "0"
            if not SMALL.fullmatch(after):
                self.error(400, "invalid_after")
                return
            with ALBUM_LOCK, ACCOUNTS.connect() as db:
                lines = pets.family_lines(db, couple_id, int(after))
            if lines is None:
                self.error(404, "no_family")
            else:
                self.text(lines)
        elif action == "pet/near":
            with ACCOUNTS.connect() as db:
                self.text(pets.near(db, couple_id, code, today()))
        elif action == "photo" or action.startswith("photo/"):
            with ALBUM_LOCK:
                version = action.removeprefix("photo").removeprefix("/")
                if not version:
                    versions = couple_album(couple_id)
                    version = str(versions[-1]) if versions else ""
                if not self.photo_visible(couple_id, version):
                    self.error(404, "no_photo")
                    return
                self.finish_response(200, (ALBUM_DIR / f"{version}.rgb565").read_bytes(),
                                     "application/x-bibi-rgb565")
        else:
            self.error(404, "not_found")

    def device_album(self, code, couple_id, holder):
        build = self.headers.get("X-BIBI-Firmware", "")
        DEVICE_SEEN[code] = (time.monotonic(),
                             int(build) if build.isascii() and build.isdecimal() and len(build) <= 9 else None)
        query = urlparse(self.path).query
        display = int(query[8:]) if re.fullmatch(r"display=[1-5]", query) else 0
        album = couple_album(couple_id)
        available = {str(version) for version in album}
        present = {str(version) for version in album_versions()}
        with ACCOUNTS.connect() as db:
            seconds = db.execute("SELECT photo_seconds FROM couples WHERE id=?", (couple_id,)).fetchone()[0]
        lines = [f"{version}\n" for version in album[-ALBUM_WINDOW:]]
        if display >= 1:
            lines.insert(0, f"SHOW {seconds}\n")
        if display >= 2:
            with ACCOUNTS.connect() as db:
                pending, count, days, together = couple.device_state(
                    db, couple_id, code, holder, available, present, today(), display >= 4)
                if display >= 3:
                    lines.insert(0, f"NEXT {couple.next_delivery(db, couple_id, code, holder, available)}\n")
            event = f'{pending["id"]} {pending["kind"]} {pending["photo"] or 0}' if pending else "0 none 0"
            lines.insert(0, f"PAIR {count} {days} {event}\n")
            if display >= 4:
                lines.insert(0, f"TOGETHER {together}\n")
            if display >= 5:
                with ACCOUNTS.connect() as db:
                    lines.insert(0, pets.status_line(db, couple_id, code))
        self.text("".join(lines))

    def device_post(self, code, action):
        ok, couple_id, holder = ACCOUNTS.authenticate(code, self.headers.get("X-BIBI-Device-Key", ""))
        if not ok:
            self.error(401, "unauthorized")
            return
        if action == "reset":
            token = self.headers.get("X-BIBI-Reset", "")
            if not re.fullmatch(r"[a-f0-9]{32}", token):
                self.error(400, "invalid_reset")
                return
            with ALBUM_LOCK:
                ACCOUNTS.reset_from_device(code, token)
            self.text("RESET\n")
            return
        if couple_id is None:
            self.error(403, "pairing_required")
            return
        kind, _, value = action.partition("/")
        with ALBUM_LOCK:
            if kind == "reaction":
                version, _, reaction = value.partition("/")
                if reaction not in REACTIONS or not self.photo_visible(couple_id, version):
                    self.error(400, "invalid_reaction")
                    return
                with ACCOUNTS.connect() as db:
                    owner = db.execute("SELECT owner FROM couples WHERE id=?", (couple_id,)).fetchone()[0]
                    couple.react(db, couple_id, version, holder if holder is not None else owner, reaction)
                self.text("SENT\n")
            elif kind == "pet" and value == "drawing":
                self.drawing(couple_id, holder)
            elif kind == "pet":
                self.pet_post(code, couple_id, value.split("/"))
            elif kind in ("delivered", "seen"):
                if not VERSION.fullmatch(value):
                    self.error(400, "invalid_ack")
                    return
                with ACCOUNTS.connect() as db:
                    if kind == "seen":
                        db.execute("DELETE FROM device_events WHERE device=? AND CAST(id AS TEXT)=?", (code, value))
                    elif self.photo_visible(couple_id, value):
                        couple.deliver(db, value, code)
                self.text("OK\n")
            else:
                self.error(404, "not_found")

    def drawing(self, couple_id, holder):
        """A drawing from the keychain: its strokes become a photo for the partner."""
        try:
            length = int(self.headers.get("Content-Length", "-1"))
        except ValueError:
            length = -1
        if not 0 < length <= drawing.MOST_BYTES:
            self.error(400, "invalid_drawing")
            return
        strokes = drawing.parse(self.rfile.read(length))
        if strokes is None:
            self.error(400, "invalid_drawing")
            return
        with ACCOUNTS.connect() as db:
            sender = holder if holder is not None else db.execute(
                "SELECT owner FROM couples WHERE id=?", (couple_id,)).fetchone()[0]
        try:
            save_photo(drawing.render(strokes), couple_id, sender)
        except (OSError, sqlite3.Error) as error:
            self.log_error("Could not store a drawing (%s)", type(error).__name__)
            self.error(503, "storage_error")
            return
        self.text("OK\n")

    def pet_post(self, code, couple_id, parts):
        """pet/me/<phase>/<stage>/<form>/<generation>[/<genes>[/<hex name>]], pet/visit/<genes>,
        pet/propose/<genes>[/<mother>/<father>], pet/answer/yes/<genes>[/<mother>/<father>], pet/answer/no, pet/act/<care>/<time>,
        pet/seen/<event>, pet/name/<hex name> (the shared pet), pet/duel/join|leave, pet/duel/score|done/<n>,
        pet/near/meet."""
        name, args = parts[0], parts[1:]
        text = None
        if name in ("me", "name") and args and not SMALL.fullmatch(args[-1]) and (name == "name" or len(args) == 6):
            text = pets.decode_name(args[-1])
            args = args[:-1]
            if text is None:
                self.error(400, "invalid_name")
                return
        if not all(SMALL.fullmatch(arg) for arg in args if not (name in ("answer", "duel", "near") and arg == args[0])):
            self.error(400, "invalid_pet")
            return
        numbers = [int(arg) for arg in args if arg.isdecimal()]
        form_ok = lambda form: 0 <= form < pets.FORMS
        genes_ok = lambda genes: 0 <= genes < pets.GENES_LIMIT
        reply = None
        with ACCOUNTS.connect() as db:
            if (name == "me" and len(args) in (4, 5) and numbers[0] <= 2 and numbers[1] <= 4 and form_ok(numbers[2])
                    and (len(args) == 4 or genes_ok(numbers[4]))):
                pets.report(db, code, *numbers, **({"name": text} if text is not None else {}))
                reply = "OK\n"
            elif name == "name" and not args and text is not None:
                reply = "OK\n" if pets.rename_family(db, couple_id, text) else None
                if reply is None:
                    self.error(409, "no_family")
                    return
            elif name == "visit" and len(args) == 1 and genes_ok(numbers[0]):
                reply = pets.visit(db, couple_id, code, numbers[0])
            elif name == "propose" and len(args) in (1, 3) and all(map(genes_ok, numbers)):
                reply = pets.propose(db, couple_id, code, numbers[0], tuple(numbers[1:]) or (0, 0))
            elif name == "answer" and args == ["no"]:
                reply = pets.answer(db, couple_id, code, False, 0)
            elif name == "answer" and len(args) in (2, 4) and args[0] == "yes" and all(map(genes_ok, numbers)):
                reply = pets.answer(db, couple_id, code, True, numbers[0], tuple(numbers[1:]) or (0, 0))
            elif name == "act" and len(args) == 2 and numbers[0] < pets.CARE_KINDS:
                reply = pets.act(db, couple_id, code, numbers[0], numbers[1])
                if reply is None:
                    self.error(409, "no_family")
                    return
            elif name == "gift" and len(args) == 1 and numbers[0] < pets.GIFT_KINDS:
                reply = pets.gift(db, couple_id, code, numbers[0])
            elif name == "near" and args == ["meet"]:
                reply = pets.meet(db, couple_id, code)
            elif name == "wave" and not args:
                reply = pets.wave(db, couple_id, code)
            elif name == "duel" and args == ["join"]:
                reply = pets.duel_join(db, couple_id, code)
            elif name == "duel" and args == ["leave"]:
                reply = pets.duel_leave(db, couple_id, code)
            elif (name == "duel" and len(args) == 2 and args[0] in ("score", "done") and SMALL.fullmatch(args[1])
                  and int(args[1]) <= 999):
                reply = pets.duel_score(db, couple_id, code, int(args[1]), args[0] == "done")
            elif name == "mood" and len(args) == 1 and numbers[0] <= pets.MOODS:
                reply = pets.mood(db, couple_id, code, numbers[0])
            elif name == "hand" and args in (["0"], ["1"]):
                reply = pets.hand(db, couple_id, code, args == ["1"])
            elif (name == "hand" and 3 <= len(args) <= 2 + pets.TAP_BATCH and args[0] in ("0", "1")
                  and numbers[1] <= 65535 and all(gap <= pets.TAP_GAP_MAX for gap in numbers[2:])):
                reply = pets.hand(db, couple_id, code, args[0] == "1", numbers[1], numbers[2:])
            elif name == "score" and len(args) == 1 and numbers[0] <= 999:
                reply = pets.score(db, couple_id, code, numbers[0], today())
            elif name == "seen" and len(args) == 1:
                pets.seen(db, code, numbers[0])
                reply = "OK\n"
        if reply is None:
            self.error(400, "invalid_pet")
        else:
            self.text(reply)

    def firmware(self, binary):
        release = firmware_release()
        if not binary:
            self.text(f"FIRMWARE {release[0]} {release[1]}\n" if release else "NONE\n")
        elif not release:
            self.error(404, "no_firmware")
        else:
            self.finish_response(200, release[2].read_bytes(), "application/octet-stream")

    # ------------------------------------------------------------------ routes

    def do_GET(self):
        path = urlparse(self.path).path
        if path == "/health":
            self.json_response(200, {"ok": True})
        elif path == "/app-api/session":
            user = ACCOUNTS.session_user(self.session_token())
            self.json_response(200, self.session_data(user))
        elif path.startswith("/app-api/couple/"):
            with ALBUM_LOCK:
                self.web_get(path.removeprefix("/app-api/couple/"))
        elif match := DEVICE_PATH.fullmatch(path):
            self.device_get(*match.groups())
        else:
            self.error(404, "not_found")

    def do_POST(self):
        path = urlparse(self.path).path
        if match := DEVICE_PATH.fullmatch(path):
            self.device_post(*match.groups())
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
        elif path in ("/app-api/register", "/app-api/login"):
            self.account_action(path)
        elif path == "/app-api/pair":
            self.pair()
        elif path in ("/app-api/invite", "/app-api/join"):
            self.partner_action(path)
        elif path == "/app-api/couple/photo":
            self.upload()
        elif path.startswith("/app-api/couple/"):
            self.couple_action(path.removeprefix("/app-api/couple/"))
        else:
            self.error(404, "not_found")

    # ------------------------------------------------------------- web actions

    def upload(self):
        user, info = self.web_user()
        if not info:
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
            self.json_response(400, {"ok": False, "error": "invalid_size", "expected": PHOTO_BYTES})
            return
        body = self.rfile.read(length)
        if len(body) != PHOTO_BYTES:
            self.json_response(400, {"ok": False, "error": "incomplete_upload"})
            return
        with ALBUM_LOCK:
            reply = self.headers.get("X-BIBI-Reply")
            unlock = self.headers.get("X-BIBI-Unlock", "0")
            now = int(time.time())
            if (reply and not self.photo_visible(info["id"], reply)) or not re.fullmatch(r"[0-9]{1,10}", unlock):
                self.error(400, "invalid_moment")
                return
            unlock_at = int(unlock)
            if unlock_at and not now < unlock_at <= now + 366 * 86400:
                self.error(400, "invalid_moment")
                return
            try:
                version = save_photo(body, info["id"], user["id"], reply, unlock_at)
            except (OSError, sqlite3.Error) as error:
                self.log_error("Could not store the uploaded photo (%s)", type(error).__name__)
                self.error(503, "storage_error")
                return
        self.json_response(200, {"ok": True, "version": str(version), "bytes": PHOTO_BYTES})

    def couple_action(self, path):
        user, info = self.web_user()
        data = self.read_json()
        if not info:
            self.error(403, "pairing_required")
            return
        if data is None:
            self.error(400, "invalid_fields")
            return
        with ALBUM_LOCK:
            if path == "display":
                seconds = data.get("photoDisplaySeconds")
                if type(seconds) is not int or seconds not in (5, 10, 30, 60):
                    self.error(400, "invalid_duration")
                    return
                ACCOUNTS.set_photo_seconds(info["id"], seconds)
                self.json_response(200, {"ok": True, "photoDisplaySeconds": seconds})
            elif path == "together":
                self.together(user, info, data)
            elif path == "pets/wave":
                with ACCOUNTS.connect() as db:
                    refused = pets.web_wave(db, info["id"], user["id"])
                if refused is None:
                    self.json_response(200, {"ok": True})
                elif refused == "no_partner":
                    self.error(400, "no_partner")
                else:
                    self.json_response(200, {"ok": False, "wait": refused})
            elif path == "pets/mood":
                value = data.get("mood")
                if type(value) is not int or not 0 <= value <= pets.MOODS:
                    self.error(400, "invalid_mood")
                    return
                with ACCOUNTS.connect() as db:
                    refused = pets.web_mood(db, info["id"], user["id"], value)
                self.json_response(200, {"ok": True, "delivered": refused is None})
            elif path == "pets/gift":
                with ACCOUNTS.connect() as db:
                    refused = pets.web_gift(db, info["id"], user["id"], today())
                if refused == "no_partner":
                    self.error(400, "no_partner")
                else:
                    self.json_response(200, {"ok": refused is None})
            elif path.startswith("devices/"):
                code = path.removeprefix("devices/")
                if data.get("remove") is True:
                    done = ACCOUNTS.release(info["id"], code)
                elif data.get("holder") in ("me", "partner"):
                    holder = user["id"] if data["holder"] == "me" else info["partner"]
                    done = holder is not None and ACCOUNTS.set_holder(info["id"], code, holder)
                else:
                    done = False
                if not done:
                    self.error(400, "invalid_device")
                    return
                self.json_response(200, {"ok": True, **self.session_data(user)})
            else:
                self.error(404, "not_found")

    def together(self, user, info, data):
        couple_id = info["id"]
        action = data.get("action")
        with ACCOUNTS.connect() as db:
            if action in ("feed", "play"):
                result = {"care": couple.care(db, couple_id, user["id"], action, today())}
            elif action == "heart":
                targets = couple.recipients(db, couple_id, user["id"])
                busy = db.execute("SELECT COUNT(*) FROM device_events WHERE seen=0 AND device IN (%s)"
                                  % ",".join("?" * len(targets)), targets).fetchone()[0] if targets else 0
                if busy >= 32:
                    self.error(429, "try_later")
                    return
                for device in targets:
                    couple.event(db, device, "heart")
                result = {}
            elif action == "react":
                version, kind = data.get("version"), data.get("kind")
                if kind not in REACTIONS or not self.photo_visible(couple_id, version):
                    self.error(400, "invalid_reaction")
                    return
                couple.react(db, couple_id, version, user["id"], kind)
                result = {}
            elif action == "since":
                day = data.get("date")
                if day is not None:
                    try:
                        valid = (isinstance(day, str) and re.fullmatch(r"\d{4}-\d{2}-\d{2}", day)
                                 and Date(1950, 1, 1) <= Date.fromisoformat(day) <= Date.fromisoformat(today()))
                    except ValueError:
                        valid = False
                    if not valid:
                        self.error(400, "invalid_date")
                        return
                ACCOUNTS.set_together_since(couple_id, day)
                result = {"togetherSince": day, "togetherDays": couple.together_days(day, today())}
            elif action == "date":
                title, starts, photo = data.get("title"), data.get("starts"), data.get("photo")
                if (not isinstance(title, str) or not 1 <= len(title.strip()) <= 38
                        or any(0xD800 <= ord(c) <= 0xDFFF for c in title)
                        or type(starts) is not int or not int(time.time()) - 86400 < starts < time.time() + 3650 * 86400
                        or (photo and not self.photo_visible(couple_id, photo))
                        or len(couple.dates(db, couple_id)) >= 8):
                    self.error(400, "invalid_date")
                    return
                db.execute("INSERT INTO dates(couple_id,title,starts,photo) VALUES (?,?,?,?)",
                           (couple_id, title.strip(), starts, photo or None))
                result = {"dates": couple.dates(db, couple_id)}
            elif action == "remove_date" and type(data.get("id")) is int:
                if not 0 < data["id"] < 2**63:
                    self.error(400, "invalid_date")
                    return
                couple.remove_date(db, couple_id, data["id"])
                result = {"dates": couple.dates(db, couple_id)}
            else:
                self.error(400, "invalid_action")
                return
        self.json_response(200, {"ok": True, **result})

    def pair(self):
        user = ACCOUNTS.session_user(self.session_token())
        data = self.read_json()
        if not user:
            self.error(401, "login_required")
            return
        with ALBUM_LOCK:
            issue, _ = ACCOUNTS.claim(user["id"], data.get("code") if data else None)
        if issue:
            self.error(409 if issue in ("device_claimed", "too_many_devices") else 400, issue)
            return
        self.json_response(200, {"ok": True, **self.session_data(user)})

    def partner_action(self, path):
        user, info = self.web_user()
        if not user:
            self.error(401, "login_required")
            return
        data = self.read_json() if path == "/app-api/join" else None
        with ALBUM_LOCK:
            if path == "/app-api/invite":
                if not info:
                    self.error(403, "pairing_required")
                elif info["partner"] is not None:
                    self.error(409, "partner_linked")
                else:
                    self.json_response(200, {"token": ACCOUNTS.issue_invite(info["id"])})
                return
            issue = ACCOUNTS.join_partner(user["id"], data.get("token") if data else None)
            if issue:
                self.error(400, issue)
            else:
                self.json_response(200, self.session_data(user))

    def account_action(self, path):
        data = self.read_json()
        if data is None:
            self.error(400, "invalid_fields")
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
    adopt_legacy_files()
    server = ThreadingHTTPServer(("127.0.0.1", 8787), Handler)
    server.serve_forever()
