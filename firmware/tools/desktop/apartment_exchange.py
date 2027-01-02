"""A shared photo frame and local note inboxes used by the desktop preview of the couple's apartment."""
import json
from pathlib import Path
import tempfile
import time

from PIL import Image, ImageOps


class ApartmentExchange:
    def __init__(self, path):
        self.path = Path(path)
        self.path.mkdir(exist_ok=True, mode=0o700)

    def photo(self):
        shared = self.path / "photo-frame.png"
        if shared.is_file():
            return shared
        # Keep photos sent in earlier versions visible after the upgrade.
        previous = [path for path in self.path.glob("photo-[01].png") if path.is_file()]
        return max(previous, key=lambda path: path.stat().st_mtime_ns, default=None)

    def send_photo(self, source):
        with Image.open(source) as source_image:
            photo = ImageOps.exif_transpose(source_image).convert("RGB")
            photo.thumbnail((800, 800))
            self._write("photo-frame.png", lambda handle: photo.save(handle, format="PNG"))

    def note(self, who):
        path = self.path / f"note-{who}.json"
        try:
            return json.loads(path.read_text(encoding="utf-8"))
        except FileNotFoundError:
            return None

    def note_is_unread(self, who, note):
        try:
            read_id = (self.path / f"note-read-{who}").read_text(encoding="ascii")
        except FileNotFoundError:
            return True
        return read_id != str(note["id"])

    def mark_note_read(self, who, note):
        self._write(f"note-read-{who}", lambda handle: handle.write(str(note["id"]).encode("ascii")))

    def send_note(self, sender, message, heart):
        message = " ".join(message.split())
        if len(message.encode("utf-8")) > 96 or not (message or heart):
            raise ValueError("Добавь сердечко или короткую записку до 96 байт (примерно 48 русских букв).")
        note = {"message": message, "heart": bool(heart), "id": time.time_ns()}
        self._write(f"note-{1 - sender}.json",
                    lambda handle: handle.write(json.dumps(note, ensure_ascii=False).encode("utf-8")))

    def _write(self, name, writer):
        temporary = None
        try:
            with tempfile.NamedTemporaryFile(dir=self.path, delete=False) as handle:
                temporary = Path(handle.name)
                writer(handle)
            temporary.replace(self.path / name)
        finally:
            if temporary is not None:
                temporary.unlink(missing_ok=True)
