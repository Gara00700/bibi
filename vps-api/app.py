#!/usr/bin/env python3
import hmac
import json
import os
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlparse


DEVICE_CODE = os.environ.get("BIBI_DEVICE_CODE", "BIBI-7K2P9")
DEVICE_KEY = os.environ["BIBI_DEVICE_KEY"]
UPLOAD_KEY = os.environ["BIBI_UPLOAD_KEY"]
ALLOWED_ORIGIN = os.environ.get(
    "BIBI_ALLOWED_ORIGIN",
    "https://bibi-couple-prototype.kznsa16.chatgpt.site",
)
DATA_DIR = Path(os.environ.get("BIBI_DATA_DIR", "/var/lib/bibi-api"))
PHOTO_BYTES = 466 * 466 * 2
PHOTO_PATH = DATA_DIR / "latest.rgb565"
META_PATH = DATA_DIR / "latest.json"
ALBUM_DIR = DATA_DIR / "album"
ALBUM_WINDOW = 32
ALBUM_LOCK = threading.Lock()


def album_versions() -> list[int]:
    return sorted(
        int(path.stem) for path in ALBUM_DIR.glob("*.rgb565")
        if path.stem.isascii() and path.stem.isdecimal()
    )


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
    with ALBUM_LOCK:
        versions = album_versions()
        version = max(time.time_ns(), versions[-1] + 1 if versions else 1)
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

    def cors_headers(self):
        origin = self.headers.get("Origin")
        if origin == ALLOWED_ORIGIN:
            self.send_header("Access-Control-Allow-Origin", origin)
            self.send_header("Vary", "Origin")
        self.send_header(
            "Access-Control-Allow-Headers",
            "content-type, x-bibi-upload-key, x-bibi-device-key, x-bibi-width, x-bibi-height",
        )
        self.send_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS")
        self.send_header("Access-Control-Max-Age", "86400")

    def finish_response(self, status: int, body: bytes, content_type: str):
        self.send_response(status)
        self.cors_headers()
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    def json_response(self, status: int, payload: dict):
        body = json.dumps(payload, ensure_ascii=False, separators=(",", ":")).encode()
        self.finish_response(status, body, "application/json; charset=utf-8")

    def authorized_device(self) -> bool:
        return same_secret(self.headers.get("X-BIBI-Device-Key"), DEVICE_KEY)

    def authorized_upload(self) -> bool:
        return same_secret(self.headers.get("X-BIBI-Upload-Key"), UPLOAD_KEY)

    def valid_device_path(self, suffix: str) -> bool:
        return urlparse(self.path).path == f"/api/devices/{DEVICE_CODE}/{suffix}"

    def do_OPTIONS(self):
        self.send_response(204)
        self.cors_headers()
        self.send_header("Content-Length", "0")
        self.end_headers()

    def do_GET(self):
        path = urlparse(self.path).path
        if path == "/health":
            self.json_response(200, {"ok": True})
            return
        if self.valid_device_path("status"):
            if not (self.authorized_device() or self.authorized_upload()):
                self.json_response(401, {"ok": False, "error": "unauthorized"})
                return
            versions = album_versions()
            payload = {"ok": True, "code": DEVICE_CODE, "hasPhoto": bool(versions)}
            if versions:
                payload.update(version=str(versions[-1]), bytes=PHOTO_BYTES)
            self.json_response(200, payload)
            return
        if self.valid_device_path("album"):
            if not self.authorized_device():
                self.json_response(401, {"ok": False, "error": "unauthorized"})
                return
            body = "".join(f"{version}\n" for version in album_versions()[-ALBUM_WINDOW:])
            self.finish_response(200, body.encode("ascii"), "text/plain; charset=ascii")
            return
        photo_prefix = f"/api/devices/{DEVICE_CODE}/photo/"
        if self.valid_device_path("photo") or path.startswith(photo_prefix):
            if not self.authorized_device():
                self.json_response(401, {"ok": False, "error": "unauthorized"})
                return
            if path.startswith(photo_prefix):
                version = path[len(photo_prefix):]
                if not (version.isascii() and version.isdecimal() and len(version) <= 20):
                    self.json_response(404, {"ok": False, "error": "no_photo"})
                    return
            else:
                versions = album_versions()
                version = str(versions[-1]) if versions else ""
            try:
                body = (ALBUM_DIR / f"{version}.rgb565").read_bytes()
            except FileNotFoundError:
                self.json_response(404, {"ok": False, "error": "no_photo"})
                return
            self.finish_response(200, body, "application/x-bibi-rgb565")
            return
        self.json_response(404, {"ok": False, "error": "not_found"})

    def do_POST(self):
        if not self.valid_device_path("photo"):
            self.json_response(404, {"ok": False, "error": "not_found"})
            return
        if not self.authorized_upload():
            self.json_response(401, {"ok": False, "error": "unauthorized"})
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
        version = save_photo(body)
        self.json_response(200, {"ok": True, "version": str(version), "bytes": PHOTO_BYTES})


if __name__ == "__main__":
    ALBUM_DIR.mkdir(parents=True, exist_ok=True)
    import_latest()
    server = ThreadingHTTPServer(("127.0.0.1", 8787), Handler)
    server.serve_forever()
