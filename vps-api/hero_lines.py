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
from pathlib import Path

API_URL = os.environ.get("DEEPSEEK_API_URL", "https://api.deepseek.com/chat/completions")
MODEL = os.environ.get("DEEPSEEK_MODEL", "deepseek-chat")
TIMEOUT = 5.0               # the keychain waits for the reply
MOST_PER_DAY = 300          # lines per couple a day; then the keychain's own
MOST_CHARS = 48             # fits the speech bubble

# Firmware commands (home_life.h: Command) and what the hero does.
COMMANDS = {0: "целует", 1: "обнимает", 2: "приносит чай", 3: "наводит порядок дома", 4: "танцует для",
            5: "смешит", 8: "щекочет", 9: "показывает сердечко из ладоней для"}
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


PERSONA_FILE = Path(os.environ.get("BIBI_HERO_PERSONA", Path(__file__).with_name("hero_persona.json")))
PACK_SLOTS = 3              # lines per command and hero in the day's pack


def persona():
    """The heroes as the couple described them (hero_persona.json), as prompt text."""
    try:
        data = json.loads(PERSONA_FILE.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return ""
    lines = []
    for key, name in (("sofa", "Софа"), ("igor", "Игорь")):
        hero = data.get(key) or {}
        if hero.get("about"):
            lines.append(hero["about"])
        if hero.get("habits"):
            lines.append(f"Привычки {name}: " + "; ".join(hero["habits"]) + ".")
        if hero.get("phrases"):
            lines.append(f"Любимые словечки {name}: " + "; ".join(hero["phrases"]) + ".")
    if data.get("shared_jokes"):
        lines.append("Общие шутки пары: " + "; ".join(data["shared_jokes"]) + ".")
    if data.get("tone"):
        lines.append(f"Тон: {data['tone']}.")
    return " ".join(lines)


def initialize(db):
    db.execute("CREATE TABLE IF NOT EXISTS hero_line_days (couple_id INTEGER NOT NULL, day TEXT NOT NULL, "
               "count INTEGER NOT NULL, PRIMARY KEY(couple_id, day))")
    db.execute("CREATE TABLE IF NOT EXISTS hero_line_packs (couple_id INTEGER NOT NULL, day TEXT NOT NULL, "
               "lines TEXT NOT NULL, PRIMARY KEY(couple_id, day))")


def _allowed_today(db, couple_id, day):
    db.execute("INSERT OR IGNORE INTO hero_line_days VALUES (?,?,0)", (couple_id, day))
    count = db.execute("SELECT count FROM hero_line_days WHERE couple_id=? AND day=?", (couple_id, day)).fetchone()[0]
    if count >= MOST_PER_DAY:
        return False
    db.execute("UPDATE hero_line_days SET count=count+1 WHERE couple_id=? AND day=?", (couple_id, day))
    return True


SYSTEM = ("Ты пишешь реплики для маленьких пиксельных героев на брелоке влюблённой пары. "
          "Герои — Софа (девушка) и Игорь (парень), живут вместе в уютной квартире. Пиши по-русски.")


def _call(body, ask_api=None):
    key = os.environ.get("DEEPSEEK_API_KEY", "")
    if ask_api is not None:
        return ask_api(body)
    if not key:
        return None
    request = urllib.request.Request(API_URL, data=json.dumps(body).encode(), method="POST", headers={
        "Content-Type": "application/json", "Authorization": f"Bearer {key}"})
    with urllib.request.urlopen(request, timeout=TIMEOUT * 4) as response:
        return json.loads(response.read())


def day_pack(db, couple_id, day, ask_api=None):
    """The day's pack of lines for the keychain to use offline: a list of
    (command, hero, line). Made once a day with one DeepSeek request; empty
    without a key."""
    row = db.execute("SELECT lines FROM hero_line_packs WHERE couple_id=? AND day=?", (couple_id, day)).fetchone()
    if row:
        return [tuple(item) for item in json.loads(row[0])]
    if not os.environ.get("DEEPSEEK_API_KEY") and ask_api is None:
        return []
    wanted = []
    for command, action in COMMANDS.items():
        for hero in (0, 1):
            other = "" if command == 3 else f" {NAMES[1 - hero]}"
            wanted.append(f'"{command}-{hero}": {NAMES[hero]} {action}{other}')
    user = ("Придумай по " + str(PACK_SLOTS) + " разные короткие реплики (до 6 слов) для каждой ситуации. "
            "Ответь только JSON-объектом: ключ — как в списке, значение — массив строк. Ситуации:\n" +
            "\n".join(wanted))
    body = {"model": MODEL, "max_tokens": 1500, "temperature": 1.2, "stream": False,
            "response_format": {"type": "json_object"},
            "messages": [{"role": "system", "content": SYSTEM + " " + persona()}, {"role": "user", "content": user}]}
    try:
        reply = _call(body, ask_api)
        data = json.loads(reply["choices"][0]["message"]["content"])
    except Exception:  # noqa: BLE001 - no pack today; the keychain keeps its own lines
        return []
    pack = []
    for command in COMMANDS:
        for hero in (0, 1):
            for text in (data.get(f"{command}-{hero}") or [])[:PACK_SLOTS]:
                line = clean(str(text))
                if line:
                    pack.append((command, hero, line))
    if pack:
        db.execute("INSERT OR REPLACE INTO hero_line_packs VALUES (?,?,?)", (couple_id, day, json.dumps(pack)))
    return pack


def ask(command, actor, hour, ask_api=None):
    """A fresh line for the hero, or None. ask_api is for tests."""
    key = os.environ.get("DEEPSEEK_API_KEY", "")
    if not key and ask_api is None:
        return None
    me, other = NAMES[actor], NAMES[1 - actor]
    action = COMMANDS[command]
    target = "" if command == 3 else f" {other}"
    system = SYSTEM + " Отвечай одной короткой репликой героя, до 6 слов, без эмодзи и кавычек. " + persona()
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
