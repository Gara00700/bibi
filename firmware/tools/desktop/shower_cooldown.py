"""Persistent real-time cooldown for showers started from the simulator menu."""
import fcntl
import json
import math
from pathlib import Path
import tempfile
import time


class ShowerCooldown:
    duration = 30 * 60

    def __init__(self, path, clock=time.time):
        self.path = Path(path)
        self.clock = clock
        self._load()

    def _load(self):
        try:
            starts = json.loads(self.path.read_text(encoding="utf-8"))
        except FileNotFoundError:
            starts = [0, 0]
        if (not isinstance(starts, list) or len(starts) != 2 or
                any(type(value) not in (int, float) or not math.isfinite(value) or value < 0
                    for value in starts)):
            raise ValueError("Invalid shower timestamps")
        return starts

    def remaining(self, participants):
        starts = self._load()
        now = self.clock()
        remaining = max((starts[who] + self.duration - now
                         for who in participants if starts[who]), default=0)
        return max(0, math.ceil(remaining))

    def start(self, participants):
        # Both paired windows share the same reservation file.
        with self.path.with_suffix(".lock").open("a") as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)
            if self.remaining(participants):
                return False
            updated = self._load()
            now = self.clock()
            for who in participants:
                updated[who] = now
            temporary = None
            try:
                with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=self.path.parent,
                                                 delete=False) as file:
                    temporary = Path(file.name)
                    json.dump(updated, file)
                temporary.replace(self.path)
            finally:
                if temporary is not None:
                    temporary.unlink(missing_ok=True)
            return True
