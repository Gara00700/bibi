"""What a hero says when one of you gives them a command on the keychain
(«Поцелуй Софу», «Убери вещи»...). A short line from DeepSeek when
DEEPSEEK_API_KEY is set (in /etc/bibi-api.env); otherwise, or when DeepSeek is
slow or fails, None and the keychain shows a line of its own.

Only the standard library is used, so the server needs no new packages.
"""

import json
import os
import re
import time
import urllib.request

API_URL = os.environ.get("DEEPSEEK_API_URL", "https://api.deepseek.com/chat/completions")
MODEL = os.environ.get("DEEPSEEK_MODEL", "deepseek-chat")
TIMEOUT = 5.0               # the keychain waits for the reply
MOST_PER_DAY = 300          # lines per couple a day; then the keychain's own
MOST_CHARS = 48             # fits the speech bubble

# Firmware commands (home_life.h: Command) and what the hero does.
COMMANDS = ["целует", "обнимает", "приносит чай", "наводит порядок дома", "танцует для", "смешит"]
NAMES = ["Софа", "Игорь"]

# Glyphs the keychain's font has: Latin, Cyrillic, digits, punctuation, — … °.
_ALLOWED = re.compile(r"[^\x20-\x7eА-Яа-яЁё—…°]")


def clean(text):
    """One short line the keychain can draw, or None."""
    text = text.strip().split("\n")[0].strip().strip('"«»“”').strip()
    text = text.replace("–", "—").replace("...", "…")
    text = _ALLOWED.sub("", text).strip()
    if len(text) > MOST_CHARS:
        cut = text[:MOST_CHARS].rsplit(" ", 1)[0].rstrip(",;:—")
        text = cut + "…"
    return text or None


def initialize(db):
    db.execute("CREATE TABLE IF NOT EXISTS hero_line_days (couple_id INTEGER NOT NULL, day TEXT NOT NULL, "
               "count INTEGER NOT NULL, PRIMARY KEY(couple_id, day))")


def _allowed_today(db, couple_id, day):
    db.execute("INSERT OR IGNORE INTO hero_line_days VALUES (?,?,0)", (couple_id, day))
    count = db.execute("SELECT count FROM hero_line_days WHERE couple_id=? AND day=?", (couple_id, day)).fetchone()[0]
    if count >= MOST_PER_DAY:
        return False
    db.execute("UPDATE hero_line_days SET count=count+1 WHERE couple_id=? AND day=?", (couple_id, day))
    return True


def ask(command, actor, hour, ask_api=None):
    """A fresh line for the hero, or None. ask_api is for tests."""
    key = os.environ.get("DEEPSEEK_API_KEY", "")
    if not key and ask_api is None:
        return None
    me, other = NAMES[actor], NAMES[1 - actor]
    action = COMMANDS[command]
    target = "" if command == 3 else f" {other}"
    system = ("Ты пишешь реплики для маленьких пиксельных героев на брелоке влюблённой пары. "
              "Герои — Софа (девушка) и Игорь (парень), живут вместе в уютной квартире. "
              "Отвечай одной короткой тёплой репликой героя на русском, до 6 слов, без эмодзи и кавычек.")
    user = (f"Сейчас {hour}:00. {me} {action}{target}. Что {me} говорит? "
            f"Говори от лица {me} (род: {'женский' if actor == 0 else 'мужской'}).")
    body = {"model": MODEL, "max_tokens": 40, "temperature": 1.3, "stream": False,
            "messages": [{"role": "system", "content": system}, {"role": "user", "content": user}]}
    try:
        if ask_api is not None:
            reply = ask_api(body)
        else:
            request = urllib.request.Request(API_URL, data=json.dumps(body).encode(), method="POST", headers={
                "Content-Type": "application/json", "Authorization": f"Bearer {key}"})
            started = time.monotonic()
            with urllib.request.urlopen(request, timeout=TIMEOUT) as response:
                reply = json.loads(response.read())
            if time.monotonic() - started > TIMEOUT:
                return None
        return clean(reply["choices"][0]["message"]["content"])
    except Exception:  # noqa: BLE001 - any failure: the keychain's own line
        return None
