"""Persistent real-time cooldown for showers started from the simulator menu."""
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
        try:
            starts = json.loads(self.path.read_text(encoding="utf-8"))
        except FileNotFoundError:
            starts = [0, 0]
        if (not isinstance(starts, list) or len(starts) != 2 or
                any(type(value) not in (int, float) or not math.isfinite(value) or value < 0
                    for value in starts)):
            raise ValueError("Invalid shower timestamps")
        self.starts = starts

    def remaining(self, participants):
        now = self.clock()
        remaining = max((self.starts[who] + self.duration - now
                         for who in participants if self.starts[who]), default=0)
        return max(0, math.ceil(remaining))

    def start(self, participants):
        if self.remaining(participants):
            return False
        now = self.clock()
        updated = self.starts.copy()
        for who in participants:
            updated[who] = now
        with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=self.path.parent,
                                         delete=False) as file:
            temporary = Path(file.name)
            try:
                json.dump(updated, file)
                file.close()
                temporary.replace(self.path)
            finally:
                temporary.unlink(missing_ok=True)
        self.starts = updated
        return True
