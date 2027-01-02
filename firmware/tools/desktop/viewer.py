#!/usr/bin/env python3
"""Native home preview, event log and controls for macOS."""
import argparse
import ctypes as C
import datetime as dt
import logging
import math
import faulthandler
from logging.handlers import RotatingFileHandler
from pathlib import Path
import resource
import socket
import os
import subprocess
import sys
import time
import tkinter as tk
from tkinter import ttk, filedialog, messagebox

from shower_cooldown import ShowerCooldown
from apartment_exchange import ApartmentExchange
from PIL import Image, ImageOps, ImageTk

HERE = Path(__file__).resolve().parent
parser = argparse.ArgumentParser()
parser.add_argument("--device", choices=("sofa", "igor"), help="Keep this window on one keychain.")
parser.add_argument("--exchange-dir", type=Path, default=HERE / ".apartment")
parser.add_argument("--build-only", action="store_true")
options = parser.parse_args()
fixed_actor = {"sofa": 0, "igor": 1}.get(options.device)
APP = HERE.parents[1] / "components" / "user_app"
BUILD = HERE / ".build"
BUILD.mkdir(parents=True, exist_ok=True)
LOG = HERE / "logs"
LOG.mkdir(exist_ok=True)
log_suffix = f"-{options.device}" if options.device else ""
handler = RotatingFileHandler(LOG / f"session{log_suffix}.log", maxBytes=5_000_000, backupCount=4, encoding="utf-8")
logging.basicConfig(level=logging.INFO, handlers=[handler], format="%(asctime)s %(levelname)s %(message)s")
log = logging.getLogger("bibi")
crash_log = open(LOG / f"crash{log_suffix}.log", "a", encoding="utf-8")
faulthandler.enable(crash_log)
lib = BUILD / "home.dylib"
sources = [APP / x for x in ("home_gfx.cpp", "home_actor.cpp", "home_shop.cpp", "home_life.cpp", "home_scene.cpp", "home_prologue.cpp")]
sources += [HERE / "bridge.cpp", APP / "home_art.c"]
stamp = max(p.stat().st_mtime for p in sources + list(APP.glob("*.h")))
if not lib.exists() or lib.stat().st_mtime < stamp:
    log.info("Compiling native renderer")
    obj = BUILD / "art.o"
    subprocess.run(["clang", "-O2", "-c", str(sources[-1]), "-o", str(obj)], check=True)
    subprocess.run(["clang++", "-std=c++17", "-O2", "-dynamiclib", "-I", str(APP),
                    *map(str, sources[:-1]), str(obj), "-o", str(lib)], check=True)
if options.build_only:
    raise SystemExit(0)
dll = C.CDLL(str(lib))
dll.render_bibi.argtypes = [C.c_int64, C.c_int, C.c_int, C.c_void_p, C.c_char_p, C.c_int, C.c_int64]
dll.start_shower.argtypes = [C.c_int, C.c_int, C.c_int64, C.c_int]
dll.start_shower.restype = None
dll.cancel_shower.argtypes = []
dll.cancel_shower.restype = None
dll.bathroom_shower_hit.argtypes = [C.c_int, C.c_int]
dll.shower_preview_start.argtypes = [C.c_int64, C.c_int]
dll.shower_preview_start.restype = C.c_int64
dll.bathroom_sink_hit.argtypes = [C.c_int, C.c_int]
dll.bathroom_preview_start.argtypes = [C.c_int64]
dll.bathroom_preview_start.restype = C.c_int64
dll.apartment_item_hit.argtypes = [C.c_int, C.c_int]
dll.bed_visit_start.argtypes = [C.c_uint32]
dll.bed_visit_phase.argtypes = [C.c_uint32]
dll.bed_visit_tap.argtypes = [C.c_uint32]
dll.bed_visit_tap.restype = None
dll.reset_shake_samples.argtypes = []
dll.reset_shake_samples.restype = None
dll.push_motion_sample.argtypes = [C.c_uint32, C.c_int16, C.c_int16, C.c_int16]
dll.shake_reaction.argtypes = [C.c_int]
dll.shake_reaction.restype = C.c_char_p
dll.set_apartment_photo.argtypes = [C.POINTER(C.c_uint16)]
dll.set_apartment_photo.restype = None
dll.set_apartment_note.argtypes = [C.c_int]
dll.set_apartment_note.restype = None
dll.wall_switch_hit.argtypes = [C.c_int, C.c_int]
dll.click_wall_switch.argtypes = [C.c_int, C.c_int, C.c_int64]
dll.click_wall_switch.restype = C.c_int
dll.home_preview_start.argtypes = [C.c_int64]
dll.home_preview_start.restype = C.c_int64
dll.set_test_pose.argtypes = [C.c_int]
dll.set_action.argtypes = [C.c_int, C.c_int, C.c_int64, C.c_int]
# Keep one window per device and replace only the matching instance.
ipc_dir = Path("/private/tmp") / f"bibi-preview-{os.getuid()}"
ipc_dir.mkdir(mode=0o700, exist_ok=True)
ipc_path = str(ipc_dir / f"viewer{log_suffix}.sock")
listener = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
try:
    listener.bind(ipc_path)
except OSError:
    try:
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as peer:
            peer.settimeout(1)
            peer.connect(ipc_path)
            peer.sendall(b"close")
    except (ConnectionRefusedError, FileNotFoundError):
        Path(ipc_path).unlink(missing_ok=True)
    for attempt in range(50):
        try:
            listener.bind(ipc_path)
            break
        except OSError:
            time.sleep(.1)
    else:
        raise RuntimeError("Не удалось закрыть предыдущий симулятор")
listener.listen(2)
listener.setblocking(False)
root = tk.Tk()
root.title(("Биби · Софа", "Биби · Игорь")[fixed_actor] if fixed_actor is not None else "Биби — симулятор")
if fixed_actor is not None:
    root.geometry(f"+{28 + fixed_actor * (root.winfo_screenwidth() // 2)}+45")
root.report_callback_exception = lambda typ, val, tb: log.error("UI error", exc_info=(typ, val, tb))
room = tk.IntVar(value=-1)
speed = tk.DoubleVar(value=1)
paused = tk.BooleanVar(value=False)
adaptive = tk.BooleanVar(value=True)
sleeping = tk.BooleanVar(value=False)
static_scene = tk.BooleanVar(value=False)
active_until = time.monotonic() + 2
last_frame = 0.0
screen_blank = False
blank_image = None
fps_count = 0
fps_since = time.monotonic()
actual_fps = 0.0

def wake_activity():
    global active_until
    active_until = time.monotonic() + 2

status = tk.StringVar()
log.info("Session started; renderer=%s", lib)
canvas = tk.Label(root)
canvas.pack(padx=16, pady=10)
speech = tk.Label(canvas, bg="#fff4e5", fg="#30232b", font=("TkDefaultFont", 14),
                  padx=12, pady=7, wraplength=355)
speech_text = ""
bar = ttk.Frame(root)
bar.pack()
names = {0: "Кухня", 1: "Зал", 2: "Ванная"}
def change_room(n):
    room.set(n)
    wake_activity()
    log.info("Room selected: %s", names.get(n, "follow"))
for n in (1, 0, 2):
    ttk.Button(bar, text=names[n], command=lambda n=n: change_room(n)).pack(side="left")
ttk.Button(bar, text="За Софой", command=lambda: change_room(-1)).pack(side="left")
ttk.Button(bar, text="За Игорем", command=lambda: change_room(-2)).pack(side="left")
location_label = ttk.Label(root)
location_label.pack()
note_notice = tk.StringVar()
ttk.Label(root, textvariable=note_notice).pack()

def frame_point(event):
    # The image is a 3× enlargement, centred in a borderless label.
    image = canvas.image
    left = (canvas.winfo_width() - image.width()) // 2
    top = (canvas.winfo_height() - image.height()) // 2
    return (event.x - left) // 3, (event.y - top) // 3

last_bed_tap = None

def click_bed():
    global last_bed_tap
    now = time.monotonic_ns() // 1_000_000
    if dll.bed_visit_phase(now):
        dll.bed_visit_tap(now)
        wake_activity()
    elif last_bed_tap is not None and now - last_bed_tap <= 430:
        last_bed_tap = None
        if messagebox.askyesno("Биби", "Пошалить вместе?", parent=root):
            if dll.bed_visit_start(time.monotonic_ns() // 1_000_000):
                change_room(1)
                log.info("Bed scene started")
            else:
                messagebox.showinfo("Биби", "Нужно, чтобы оба были дома", parent=root)
    else:
        last_bed_tap = now

def click_room(event):
    global last_bed_tap
    if sleeping.get() or screen_blank or not hasattr(canvas, "image"):
        return
    point = frame_point(event)
    item = dll.apartment_item_hit(*point)
    if item == 3:
        click_bed()
        return
    last_bed_tap = None
    setting = dll.click_wall_switch(*point, time.monotonic_ns() // 1_000_000)
    if setting:
        wake_activity()
        log.info("Wall switch: %s", "on" if setting > 0 else "off")
    elif dll.bathroom_sink_hit(*point):
        play_brushing()
    elif dll.bathroom_shower_hit(*point):
        show_shower_choices(event)
    else:
        if item == 1: open_photo_frame()
        if item == 2: open_fridge_note()

def room_pointer(event):
    over_switch = (not sleeping.get() and not screen_blank and hasattr(canvas, "image")
                   and (dll.wall_switch_hit(*frame_point(event))
                        or dll.bathroom_sink_hit(*frame_point(event))
                        or dll.bathroom_shower_hit(*frame_point(event))
                        or dll.apartment_item_hit(*frame_point(event))))
    canvas.configure(cursor="hand2" if over_switch else "")

canvas.configure(borderwidth=0, highlightthickness=0, padx=0, pady=0)
canvas.bind("<Button-1>", click_room)
canvas.bind("<Motion>", room_pointer)
canvas.bind("<Leave>", lambda _: canvas.configure(cursor=""))

ttk.Checkbutton(root, text="Пауза", variable=paused, command=lambda: log.info("Paused=%s", paused.get())).pack()
ttk.Checkbutton(root, text="Адаптивный FPS", variable=adaptive,
                command=lambda: log.info("Adaptive=%s", adaptive.get())).pack()
ttk.Checkbutton(root, text="Погасить экран", variable=sleeping,
                command=lambda: log.info("Screen sleep=%s", sleeping.get())).pack()
ttk.Checkbutton(root, text="Почти неподвижная сцена", variable=static_scene,
                command=lambda: log.info("Static scene=%s", static_scene.get())).pack()
ttk.Scale(root, from_=1, to=60, orient="horizontal", variable=speed,
          command=lambda v: log.info("Speed=%s", v)).pack(fill="x", padx=20)
test_mode = tk.StringVar(value="Обычный день")
test_labels = ["Обычный день", "Стол · печать", "Стол · телефон", "Стол · сидит", "Стол · стоит",
               "Стол · потягивается", "Стол · зевает", "Стол · прикрывает лицо", "Стол · дремлет"]
def select_test(event=None):
    n = test_labels.index(test_mode.get())
    dll.set_test_pose(-1 if n == 0 else actor.get() * 8 + n - 1)
    wake_activity()
    log.info("Pose test: %s", test_mode.get())
test_box = ttk.Combobox(root, textvariable=test_mode, state="readonly",
    values=test_labels)
test_box.pack(pady=5)
test_box.bind("<<ComboboxSelected>>", select_test)
ttk.Label(root, text="Сценки героев").pack()
commands = ["Поцеловать", "Обнять", "Чай", "Убраться", "Танцевать", "Пошутить", "Прогулка", "Созвон", "Щекотать", "Сердце"]
controls = ttk.Frame(root)
controls.pack()
actor = tk.IntVar(value=0 if fixed_actor is None else fixed_actor)
exchange = ApartmentExchange(options.exchange_dir)
hero_names = ("Софа", "Игорь")
seen_notes = set()
previous_locations = {}

apartment_stamp = None
fridge_stamp = None

def update_fridge_button(who, note):
    label = "Холодильник"
    if note:
        label = "♥ Новая записка" if exchange.note_is_unread(who, note) else "Холодильник · Записка"
    fridge_button.configure(text=label)

def refresh_apartment():
    global apartment_stamp, fridge_stamp
    who = actor.get()
    path = exchange.photo()
    if path:
        with Image.open(path) as photo:
            thumbnail = ImageOps.fit(photo.convert("RGB"), (12, 14), Image.Resampling.LANCZOS)
            pixels = thumbnail.tobytes()
            colors = [(pixels[i] >> 3) << 11 | (pixels[i + 1] >> 2) << 5 | (pixels[i + 2] >> 3)
                      for i in range(0, len(pixels), 3)]
        dll.set_apartment_photo((C.c_uint16 * len(colors))(*colors))
    else:
        dll.set_apartment_photo(None)
    note = exchange.note(who)
    dll.set_apartment_note((2 if note["heart"] else 1) if note else 0)
    apartment_stamp = path.stat().st_mtime_ns if path else None
    fridge_stamp = note["id"] if note else None
    update_fridge_button(who, note)

def poll_apartment():
    try:
        path = exchange.photo()
        stamp = path.stat().st_mtime_ns if path else None
        note = exchange.note(actor.get())
        note_id = note["id"] if note else None
        photo_changed = stamp != apartment_stamp
        note_changed = note_id != fridge_stamp
        if photo_changed or note_changed:
            refresh_apartment()
            wake_activity()
            if note_changed and note and exchange.note_is_unread(actor.get(), note):
                note_notice.set("Новая записка на холодильнике")
                display("Получена записка от половинки")
                log.info("Fridge note received")
            elif photo_changed and path:
                note_notice.set("Новое фото в рамке")
                display("Получено фото для общей рамки")
                log.info("Shared frame updated from the other window")
    except (OSError, ValueError, KeyError):
        log.exception("Could not refresh apartment exchange")
    finally:
        root.after(450, poll_apartment)

def change_actor():
    select_test()
    refresh_apartment()

def open_photo_frame():
    who = actor.get()
    panel = tk.Toplevel(root)
    panel.title(f"Фоторамка · {hero_names[who]}")
    path = exchange.photo()
    if path:
        with Image.open(path) as photo:
            photo.thumbnail((420, 420))
            preview = ImageTk.PhotoImage(photo, master=panel)
        label = ttk.Label(panel, image=preview)
        label.image = preview
        label.pack(padx=16, pady=12)
    else:
        ttk.Label(panel, text="Здесь появится последнее отправленное фото пары.").pack(padx=16, pady=12)

    def send():
        path = filedialog.askopenfilename(parent=panel, filetypes=[("Фотографии", "*.png *.jpg *.jpeg *.webp")])
        if path:
            try:
                exchange.send_photo(path)
            except (OSError, ValueError):
                messagebox.showerror("Биби", "Не удалось открыть фото.", parent=panel)
                return
            refresh_apartment()
            wake_activity()
            log.info("Shared frame updated by %s", hero_names[who])
            panel.destroy()

    ttk.Button(panel, text=f"Отправить фото · {hero_names[1 - who]}", command=send).pack(pady=(0, 12))

def open_fridge_note():
    who = actor.get()
    panel = tk.Toplevel(root)
    panel.title(f"Холодильник · {hero_names[who]}")
    note = exchange.note(who)
    if note:
        ttk.Label(panel, text=f"Последняя записка · {hero_names[1 - who]}").pack(padx=16, pady=(12, 0))
        text = note["message"] + (" ♥" if note["heart"] else "")
        ttk.Label(panel, text=text.strip(), wraplength=290).pack(padx=16, pady=(4, 12))
        if exchange.note_is_unread(who, note):
            try:
                exchange.mark_note_read(who, note)
            except OSError:
                log.exception("Could not mark fridge note as read")
            else:
                update_fridge_button(who, note)
                if "записк" in note_notice.get().lower():
                    note_notice.set("")
    else:
        ttk.Label(panel, text="На холодильнике пока нет записок.").pack(padx=16, pady=12)
    entry = ttk.Entry(panel, width=34)
    entry.pack(padx=16, pady=5)
    heart = tk.BooleanVar(master=panel, value=False)
    ttk.Checkbutton(panel, text="Нарисовать сердечко ♥", variable=heart).pack(pady=5)

    def send():
        try:
            exchange.send_note(who, entry.get(), heart.get())
        except (OSError, ValueError) as error:
            messagebox.showerror("Биби", str(error), parent=panel)
            return
        log.info("Preview fridge note delivered to %s", hero_names[1 - who])
        if actor.get() == 1 - who:
            refresh_apartment()
        panel.destroy()

    ttk.Button(panel, text=f"Оставить записку · {hero_names[1 - who]}", command=send).pack(pady=(2, 12))
    ttk.Button(panel, text="Закрыть", command=panel.destroy).pack(pady=(0, 12))
    entry.focus_set()

if fixed_actor is None:
    ttk.Radiobutton(controls, text="Софа", variable=actor, value=0, command=change_actor).pack(side="left")
    ttk.Radiobutton(controls, text="Игорь", variable=actor, value=1, command=change_actor).pack(side="left")
else:
    ttk.Label(controls, text=f"Брелок · {hero_names[fixed_actor]}").pack(side="left")
ttk.Button(controls, text="Рамка", command=open_photo_frame).pack(side="left", padx=4)
fridge_button = ttk.Button(controls, text="Холодильник", command=open_fridge_note)
fridge_button.pack(side="left", padx=4)
refresh_apartment()
root.after(450, poll_apartment)
actions = ttk.Frame(root)
actions.pack()
buf = C.create_string_buffer(155 * 155 * 3)
info = C.create_string_buffer(256)
sim = time.time()
last = time.monotonic()
def wall_time():
    local = dt.datetime.fromtimestamp(sim)
    return (local - dt.datetime(1970, 1, 1)).total_seconds()
def play_from(start, target_room):
    global sim, last
    local_start = dt.datetime(1970, 1, 1) + dt.timedelta(seconds=start)
    sim = local_start.timestamp()
    last = time.monotonic()
    test_mode.set(test_labels[0])
    select_test()
    dll.set_action(-1, 0, start, 0)
    dll.cancel_shower()
    speed.set(1)
    paused.set(False)
    sleeping.set(False)
    change_room(target_room)
    return local_start

def start_at_home():
    start = dll.home_preview_start(int(wall_time()))
    if start < 0:
        messagebox.showinfo("Биби", "В расписании не нашлось общего времени дома.")
        return
    log.info("Both heroes at home: %s", play_from(start, -2 if fixed_actor == 1 else -1).isoformat())

def play_brushing():
    start = dll.bathroom_preview_start(int(wall_time()))
    if start < 0:
        messagebox.showinfo("Биби", "Сценку с зубными щётками не удалось найти в расписании.")
        return
    log.info("Started bathroom brushing scene: %s", play_from(start, 2).isoformat())

try:
    shower_cooldown = ShowerCooldown(LOG / "shower-cooldown.json")
except (OSError, ValueError):
    log.exception("Could not load shower cooldown")
    shower_cooldown = None

def shower_wait_label(seconds):
    minutes, seconds = divmod(seconds, 60)
    return f"{minutes:02d}:{seconds:02d}"

def play_shower(who, shared=False):
    global last
    participants = (0, 1) if shared else (who,)
    if shower_cooldown is None:
        return
    try:
        if not shower_cooldown.start(participants):
            wait = shower_wait_label(shower_cooldown.remaining(participants))
            messagebox.showinfo("Биби", f"Душ снова доступен через {wait}.")
            return
    except (OSError, ValueError):
        log.exception("Could not save shower cooldown")
        messagebox.showerror("Биби", "Не удалось сохранить время душа.")
        return
    wall = wall_time()
    test_mode.set(test_labels[0])
    select_test()
    speed.set(1)
    paused.set(False)
    last = time.monotonic()
    dll.start_shower(who, int(shared), int(wall), int(wall % 1 * 1000))
    change_room(2)
    log.info("Started walking to shower: actor=%s shared=%s", who, shared)

shower_menu = tk.Menu(root, tearoff=False)
def show_shower_choices(event):
    who = actor.get()
    shower_menu.delete(0, "end")
    for shared, title in (
        (False, "Пойти одной" if who == 0 else "Пойти одному"),
        (True, "Пригласить Игоря" if who == 0 else "Пригласить Софу"),
    ):
        participants = (0, 1) if shared else (who,)
        try:
            wait = shower_cooldown.remaining(participants) if shower_cooldown else None
        except (OSError, ValueError):
            wait = None
            log.exception("Could not read shower cooldown")
        if wait:
            title += f" · через {shower_wait_label(wait)}"
        elif wait is None:
            title += " · таймер недоступен"
        shower_menu.add_command(label=title, state="disabled" if wait is None or wait > 0 else "normal",
                                command=lambda shared=shared: play_shower(who, shared))
    shower_menu.tk_popup(event.x_root, event.y_root)

ttk.Button(bar, text="Оба дома", command=start_at_home).pack(side="left")
start_at_home()

def preview_shake():
    started = time.monotonic_ns() // 1_000_000
    dll.reset_shake_samples()
    shake_button.state(["disabled"])

    def sample():
        now = time.monotonic_ns() // 1_000_000
        elapsed = now - started
        x = round(22500 * math.sin(2 * math.pi * elapsed / 240))
        if dll.push_motion_sample(now, x, 0, 16384):
            log.info("Sustained shake triggered in the preview")
            wake_activity()
            root.after(5200, lambda: shake_button.state(["!disabled"]))
        elif elapsed >= 2500 or sleeping.get():
            dll.reset_shake_samples()
            shake_button.state(["!disabled"])
        else:
            root.after(20, sample)

    sample()

shake_button = ttk.Button(root, text="Трясти Биби · 2 сек", command=preview_shake)
shake_button.pack(pady=4)

def command(n):
    wake_activity()
    wall = wall_time()
    ok = dll.set_action(n, actor.get(), int(wall), int(wall % 1 * 1000))
    log.info("Command=%s actor=%s accepted=%s", n, actor.get(), bool(ok))
    if not ok:
        messagebox.showinfo("Биби", "Сейчас герои не могут выполнить эту сценку.")
for i, title in enumerate(commands):
    ttk.Button(actions, text=title, command=lambda n=i: command(n)).grid(row=i//5, column=i%5)
ttk.Label(root, textvariable=status).pack(pady=8)
logs = tk.Text(root, height=6, width=70, state="disabled")
logs.pack(fill="both", padx=10, pady=5)
def display(message):
    logs.configure(state="normal")
    logs.insert("end", message + "\n")
    logs.see("end")
    logs.configure(state="disabled")
def save_frame():
    dest = filedialog.asksaveasfilename(defaultextension=".ppm")
    if dest:
        Path(dest).write_bytes(b"P6 155 155 255\n" + buf.raw)
        log.info("Frame saved")
ttk.Button(root, text="Сохранить кадр", command=save_frame).pack()
frames = 0
last_report = 0
last_state = ""
def tick():
    global sim, last, frames, last_report, last_state, fps_count, fps_since, actual_fps, last_frame, screen_blank, blank_image, speech_text
    try:
        now = time.monotonic()
        if not paused.get():
            sim += (now - last) * speed.get()
        last = now
        # No renderer calls while the simulated screen is asleep.
        if sleeping.get():
            if not screen_blank:
                blank_image = tk.PhotoImage(width=465, height=465)
                blank_image.put("#000000", to=(0, 0, 465, 465))
                canvas.configure(image=blank_image, width=0, height=0)
                screen_blank = True
                canvas.configure(cursor="")
                speech.place_forget()
                speech_text = ""
                log.info("Rendering suspended")
            status.set("Экран спит · отрисовка остановлена")
            root.after(500, tick)
            return
        if screen_blank:
            screen_blank = False
            wake_activity()
            log.info("Rendering resumed")
        target = 30 if not adaptive.get() or now < active_until else (2 if static_scene.get() else 12)
        if now - last_frame < 1 / target:
            root.after(max(1, int((1 / target - (now - last_frame)) * 1000)), tick)
            return
        last_frame = now
        start = time.perf_counter()
        wall = wall_time()
        width = dll.render_bibi(int(wall), int(wall % 1 * 1000), room.get(), buf, info, len(info), int(now * 1000))
        image = tk.PhotoImage(data=f"P6 {width} {width} 255\n".encode() + buf.raw, format="PPM").zoom(3)
        canvas.configure(image=image, width=0, height=0)
        canvas.image = image
        ms = (time.perf_counter() - start) * 1000
        rss = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss / 1048576
        state = info.value.decode()
        fields = dict(part.split("=", 1) for part in state.split() if "=" in part)
        locations = {"0": "Кухня", "1": "Зал", "2": "Ванная", "3": "Вне дома"}
        location_label.configure(text="Софа — " + locations.get(fields.get("sofa_room"), "?") +
                                 "   ·   Игорь — " + locations.get(fields.get("igor_room"), "?"))
        line = {"1": "Эй, кто выключил свет?", "2": "Включи скорее, ничего не видно!"}.get(fields.get("line"))
        speaker = {"0": "Софа", "1": "Игорь"}.get(fields.get("speaker"))
        shake_speaker = int(fields.get("shake_speaker", "-1"))
        if shake_speaker in (0, 1):
            reply = f"{hero_names[shake_speaker]} — {dll.shake_reaction(shake_speaker).decode()}"
        elif fields.get("spin") == "1":
            reply = ""
        elif fields.get("room") == "1" and fields.get("bed_phase") == "5":
            reply = "Софа и Игорь — Я всё!"
        else:
            reply = f"{speaker} — {line}" if speaker and line else ""
        who = actor.get()
        location = fields.get(("sofa_room", "igor_room")[who])
        if location != previous_locations.get(who):
            previous_locations[who] = location
            note = exchange.note(who) if location == "0" else None
            if note and note["id"] not in seen_notes and exchange.note_is_unread(who, note):
                seen_notes.add(note["id"])
                log.info("%s noticed a note on the fridge", hero_names[who])
                notice = f"{hero_names[who]} заметил{'а' if who == 0 else ''} записку на холодильнике"
                note_notice.set(notice)
                root.after(4200, lambda: note_notice.set("") if note_notice.get() == notice else None)
        if reply != speech_text:
            speech_text = reply
            if reply:
                speech.configure(text=reply)
                speech.place(relx=.5, y=18, anchor="n")
                log.info("Light reaction: %s", reply)
            else:
                speech.place_forget()
        if state != last_state:
            log.info("World changed: %s", state)
            last_state = state
        frames += 1
        fps_count += 1
        if now - fps_since >= 1:
            actual_fps = fps_count / (now - fps_since)
            fps_count = 0
            fps_since = now
        status.set(f"{dt.datetime.fromtimestamp(sim):%H:%M:%S} · {actual_fps:.1f} FPS / цель {target} · кадр {ms:.1f} мс · пик Mac {rss:.1f} МБ\n{info.value.decode()}")
        if now - last_report >= 5:
            entry = f"target_fps={target} actual_fps={actual_fps:.1f} frames={frames} render_ms={ms:.1f} peak_rss_mb={rss:.1f} {info.value.decode()}"
            log.info(entry)
            display(entry)
            frames = 0
            last_report = now
    except Exception:
        log.exception("Frame failed")
        display("Ошибка кадра. Подробности в logs/session.log")
    root.after(1, tick)
def close():
    log.info("Session closed")
    listener.close()
    Path(ipc_path).unlink(missing_ok=True)
    root.destroy()

def check_previous():
    try:
        conn, _ = listener.accept()
    except BlockingIOError:
        root.after(200, check_previous)
        return
    with conn:
        conn.settimeout(.1)
        try:
            request = conn.recv(32)
        except OSError:
            request = b""
    if request == b"close":
        close()
    else:
        root.after(200, check_previous)

root.after(200, check_previous)
root.protocol("WM_DELETE_WINDOW", close)
tick()
root.mainloop()
