import io
import json
import os
import sqlite3
from pathlib import Path
import tempfile
import time
import unittest
from unittest.mock import patch

with patch.dict(os.environ, {"BIBI_DEVICE_KEY": "test-device-key"}):
    import app
    import couple
    import together as link

KEY_A = "a" * 64
KEY_B = "b" * 64
CODE_A = "BIBI-A1B2C3"
CODE_B = "BIBI-D4E5F6"


class BibiTestCase(unittest.TestCase):
    def setUp(self):
        folder = self.enterContext(tempfile.TemporaryDirectory())
        self.data_dir = Path(folder)
        self.album = self.data_dir / "album"
        self.album.mkdir()
        self.enterContext(patch.multiple(
            app, ALBUM_DIR=self.album, DEVICE_SEEN={}, THUMBS={}, FIRMWARE_DIR=self.data_dir / "firmware",
            ACCOUNTS=app.Accounts(self.data_dir / "accounts.sqlite3", app.LEGACY_CODE, app.LEGACY_KEY),
        ))
        self.pixels = bytes(app.PHOTO_BYTES)

    def call(self, method, path, data=None, cookie=None, *, device=None, headers=None):
        handler = app.Handler.__new__(app.Handler)
        handler.path = path
        body = data if isinstance(data, bytes) else json.dumps(data).encode()
        handler.rfile = io.BytesIO(body)
        handler.headers = {
            "Origin": app.WEB_ORIGIN, "Content-Length": str(len(body)),
            "Content-Type": "application/x-bibi-rgb565" if isinstance(data, bytes) else "application/json",
        }
        if cookie:
            handler.headers["Cookie"] = f"{app.COOKIE_NAME}={cookie}"
        if device:
            handler.headers["X-BIBI-Device-Key"] = device
        handler.headers.update(headers or {})
        output = []
        handler.log_error = lambda *args: None
        handler.finish_response = lambda status, body, content_type, cookie=None: output.append((status, body, cookie))
        getattr(handler, "do_" + method)()
        return output[0]

    def json(self, *args, **kwargs):
        status, body, _ = self.call(*args, **kwargs)
        self.assertEqual(status, 200, body)
        return json.loads(body)

    def signup(self, name):
        fields = {"name": name, "email": f"{name}@example.test", "password": "fixture-password"}
        status, _, cookie = self.call("POST", "/app-api/register", fields)
        self.assertEqual(status, 200)
        return cookie

    def pair(self, code, key, cookie):
        status, body, _ = self.call("GET", f"/api/devices/{code}/pairing", device=key)
        self.assertEqual(status, 200, body)
        self.assertTrue(body.startswith(b"PAIR "), body)
        return self.call("POST", "/app-api/pair", {"code": body.decode()[5:13]}, cookie)

    def upload(self, cookie, headers=None):
        return self.json("POST", "/app-api/couple/photo", self.pixels, cookie, headers=headers)["version"]

    def album_lines(self, code, key, display=4):
        status, body, _ = self.call("GET", f"/api/devices/{code}/album?display={display}", device=key)
        self.assertEqual(status, 200, body)
        return body.decode().splitlines()

    def line(self, lines, prefix):
        return next((line for line in lines if line.startswith(prefix + " ")), None)


class CoupleTests(BibiTestCase):
    def setUp(self):
        super().setUp()
        app.ACCOUNTS.initialize()
        self.me = self.signup("me")
        self.her = self.signup("her")
        self.assertEqual(self.pair(CODE_A, KEY_A, self.me)[0], 200)
        token = self.json("POST", "/app-api/invite", {}, self.me)["token"]
        self.json("POST", "/app-api/join", {"token": token}, self.her)
        self.assertEqual(self.pair(CODE_B, KEY_B, self.her)[0], 200)

    def test_pairing_binds_the_key_shown_on_screen(self):
        self.assertEqual(self.call("GET", f"/api/devices/{CODE_A}/album", device=KEY_B)[0], 401)
        self.assertEqual(self.call("GET", f"/api/devices/{CODE_A}/pairing", device=KEY_B)[0], 401)
        self.assertEqual(self.call("GET", f"/api/devices/{CODE_A}/pairing", device=KEY_A)[1], b"PAIRED\n")
        stranger = self.signup("stranger")
        code = "BIBI-777777"
        first = self.call("GET", f"/api/devices/{code}/pairing", device="c" * 64)[1]
        # Another key cannot replace a live pairing code for the same keychain.
        self.assertEqual(self.call("GET", f"/api/devices/{code}/pairing", device="d" * 64)[0], 409)
        self.assertEqual(self.call("POST", "/app-api/pair", {"code": first.decode()[5:13]}, stranger)[0], 200)
        self.assertEqual(self.call("GET", f"/api/devices/{code}/album", device="d" * 64)[0], 401)
        self.assertEqual(self.call("GET", f"/api/devices/{code}/album", device="c" * 64)[0], 200)
        # A third keychain does not fit into a couple.
        status, body, _ = self.call("GET", "/api/devices/BIBI-999999/pairing", device="e" * 64)
        self.assertEqual(self.call("POST", "/app-api/pair", {"code": body.decode()[5:13]}, self.me)[0], 409)

    def test_apartment_shares_latest_photo_but_routes_notes_to_recipient(self):
        self.upload(self.me)
        self.upload(self.her)
        last_photo = self.upload(self.me)
        self.upload(self.her, headers={"X-BIBI-Unlock": str(int(time.time()) + 3600)})
        path = "/app-api/couple/fridge-note"
        note = {"message": "Чай на кухне", "heart": True}
        self.assertTrue(self.json("POST", path, note, self.me)["ok"])
        self.assertEqual(self.json("GET", path, cookie=self.her)["note"], note)
        self.assertIsNone(self.json("GET", path, cookie=self.me)["note"])
        self.assertEqual(self.call("POST", path, {"message": "я" * 49}, self.me)[0], 400)

        def apartment(code, key):
            status, body, _ = self.call("GET", f"/api/devices/{code}/album?display=6", device=key)
            self.assertEqual(status, 200)
            return self.line(body.decode().splitlines(), "APT")

        self.assertEqual(apartment(CODE_A, KEY_A), f"APT {last_photo} 0 -")
        self.assertIsNone(self.line(self.album_lines(CODE_A, KEY_A, 5), "APT"))
        reply = apartment(CODE_B, KEY_B).split()
        self.assertEqual(reply[2:], ["1", note["message"].encode().hex()])
        self.assertEqual(reply[1], last_photo)
        stranger = self.signup("outside-note")
        code, key = "BIBI-F12345", "c" * 64
        self.assertEqual(self.pair(code, key, stranger)[0], 200)
        self.assertIsNone(self.json("GET", path, cookie=stranger)["note"])
        self.assertEqual(apartment(code, key), "APT 0 0 -")

    def test_photos_go_to_the_other_persons_keychain(self):
        mine = self.upload(self.me)
        self.assertEqual(self.line(self.album_lines(CODE_B, KEY_B), "NEXT"), f"NEXT {mine}")
        self.assertEqual(self.line(self.album_lines(CODE_A, KEY_A), "NEXT"), "NEXT 0")
        hers = self.upload(self.her)
        self.assertEqual(self.line(self.album_lines(CODE_A, KEY_A), "NEXT"), f"NEXT {hers}")
        # Both photos are in the shared album of both keychains.
        for code, key in ((CODE_A, KEY_A), (CODE_B, KEY_B)):
            self.assertEqual(self.album_lines(code, key)[-2:], [mine, hers])
        self.call("POST", f"/api/devices/{CODE_B}/delivered/{mine}", device=KEY_B)
        self.assertEqual(self.line(self.album_lines(CODE_B, KEY_B), "NEXT"), "NEXT 0")
        photos = self.json("GET", "/app-api/couple/moments", cookie=self.me)["photos"]
        self.assertEqual([(p["sender"], p["delivered"]) for p in photos], [("partner", False), ("me", True)])

    def test_reaction_reaches_the_sender_keychain_only_in_new_format(self):
        mine = self.upload(self.me)
        self.assertEqual(self.call("POST", f"/api/devices/{CODE_B}/reaction/{mine}/kiss", device=KEY_B)[1],
                         b"SENT\n")
        state = self.line(self.album_lines(CODE_A, KEY_A), "PAIR").split()
        self.assertEqual(state[4:], ["r-kiss", "0"])
        self.assertEqual(self.line(self.album_lines(CODE_A, KEY_A, 3), "PAIR").split()[4], "none")
        self.assertEqual(self.line(self.album_lines(CODE_B, KEY_B), "PAIR").split()[4], "none")
        photo = self.json("GET", "/app-api/couple/moments", cookie=self.me)["photos"][0]
        self.assertEqual((photo["reaction"], photo["partnerReaction"], photo["myReaction"]),
                         ("kiss", "kiss", None))
        # She can react from the web app as well.
        self.json("POST", "/app-api/couple/together", {"action": "react", "version": mine, "kind": "heart"}, self.her)
        self.assertEqual(self.json("GET", "/app-api/couple/moments", cookie=self.me)["photos"][0]["reaction"],
                         "heart")

    def test_album_thumbnails(self):
        pixels = bytearray(app.PHOTO_BYTES)
        pixels[(2 * 466 + 6) * 2:(2 * 466 + 6) * 2 + 2] = b"\x12\x34"  # thumbnail pixel (1, 0)
        version = self.json("POST", "/app-api/couple/photo", bytes(pixels), self.me)["version"]
        status, body, _ = self.call("GET", "/app-api/couple/thumb/" + version, cookie=self.her)
        self.assertEqual((status, len(body)), (200, 116 * 116 * 2))
        self.assertEqual(body[2:4], b"\x12\x34")
        self.assertEqual(self.call("GET", "/app-api/couple/thumb/" + version, cookie=self.signup("x"))[0], 403)

    def test_thinking_of_you_goes_to_the_partner(self):
        self.json("POST", "/app-api/couple/together", {"action": "heart"}, self.me)
        self.assertEqual(self.line(self.album_lines(CODE_B, KEY_B), "PAIR").split()[4], "heart")
        self.assertEqual(self.line(self.album_lines(CODE_A, KEY_A), "PAIR").split()[4], "none")

    def test_days_together_and_anniversaries(self):
        self.assertEqual(self.album_lines(CODE_A, KEY_A)[0], "TOGETHER -1")
        self.assertEqual(self.call("POST", "/app-api/couple/together",
                                   {"action": "since", "date": "2999-01-01"}, self.me)[0], 400)
        with patch("app.today", return_value="2026-04-11"):
            result = self.json("POST", "/app-api/couple/together", {"action": "since", "date": "2026-01-01"}, self.her)
            self.assertEqual(result["togetherDays"], 100)
            lines = self.album_lines(CODE_A, KEY_A)
            self.assertEqual(lines[0], "TOGETHER 100")
            event = lines[1].split()
            self.assertEqual(event[4], "together")
            self.call("POST", f"/api/devices/{CODE_A}/seen/{event[3]}", device=KEY_A)
            self.assertEqual(self.line(self.album_lines(CODE_A, KEY_A), "PAIR").split()[4], "none")
            self.assertEqual(self.line(self.album_lines(CODE_B, KEY_B), "PAIR").split()[4], "together")
        self.assertEqual(self.json("GET", "/app-api/couple/together", cookie=self.me)["togetherSince"], "2026-01-01")

    def test_surprise_waits_for_its_time_on_the_partner_keychain(self):
        unlock = int(time.time()) + 30
        surprise = self.upload(self.me, {"X-BIBI-Unlock": str(unlock)})
        self.assertNotIn(surprise, self.album_lines(CODE_B, KEY_B))
        self.assertEqual(self.line(self.album_lines(CODE_B, KEY_B), "PAIR").split()[1], "1")
        self.assertEqual(self.line(self.album_lines(CODE_A, KEY_A), "PAIR").split()[1], "0")
        self.assertEqual(self.call("GET", "/app-api/couple/photo/" + surprise, cookie=self.her)[0], 404)
        with patch("time.time", return_value=unlock + 1):
            state = self.line(self.album_lines(CODE_B, KEY_B), "PAIR").split()
            self.assertEqual(state[4:], ["surprise", surprise])
            self.assertEqual(self.call("GET", f"/api/devices/{CODE_B}/photo/{surprise}", device=KEY_B)[1],
                             self.pixels)

    def test_dates_and_settings_are_shared(self):
        result = self.json("POST", "/app-api/couple/together",
                           {"action": "date", "title": "Встреча", "starts": int(time.time()) - 2}, self.me)
        for code, key in ((CODE_A, KEY_A), (CODE_B, KEY_B)):
            self.assertEqual(self.line(self.album_lines(code, key), "PAIR").split()[4], "date")
        self.json("POST", "/app-api/couple/together", {"action": "remove_date", "id": result["dates"][0]["id"]},
                  self.her)
        self.assertEqual(self.line(self.album_lines(CODE_A, KEY_A), "PAIR").split()[4], "none")
        self.json("POST", "/app-api/couple/display", {"photoDisplaySeconds": 30}, self.her)
        self.assertIn("SHOW 30", self.album_lines(CODE_A, KEY_A))

    def test_holder_can_change_and_device_can_leave(self):
        self.json("POST", f"/app-api/couple/devices/{CODE_A}", {"holder": "partner"}, self.me)
        devices = self.json("GET", "/app-api/couple/status", cookie=self.me)["devices"]
        self.assertEqual([d["holder"] for d in devices], ["partner", "partner"])
        self.assertEqual(self.call("POST", f"/api/devices/{CODE_A}/reset", device=KEY_A,
                                   headers={"X-BIBI-Reset": "1" * 32})[1], b"RESET\n")
        self.assertEqual(self.call("GET", f"/api/devices/{CODE_A}/album", device=KEY_A)[0], 403)
        self.assertEqual(len(self.json("GET", "/app-api/couple/status", cookie=self.me)["devices"]), 1)
        self.json("POST", f"/app-api/couple/devices/{CODE_B}", {"remove": True}, self.her)
        self.assertFalse(self.json("GET", "/app-api/session", cookie=self.me)["paired"])

    def test_late_keychain_does_not_replay_old_photos(self):
        old = self.upload(self.me)
        self.json("POST", f"/app-api/couple/devices/{CODE_B}", {"remove": True}, self.her)
        self.assertEqual(self.pair(CODE_B, KEY_B, self.her)[0], 200)
        self.assertEqual(self.line(self.album_lines(CODE_B, KEY_B), "NEXT"), "NEXT 0")
        self.assertIn(old, self.album_lines(CODE_B, KEY_B))

    def test_strangers_see_nothing(self):
        stranger = self.signup("stranger")
        photo = self.upload(self.me)
        self.assertEqual(self.call("GET", "/app-api/couple/moments", cookie=stranger)[0], 403)
        self.assertEqual(self.call("POST", "/app-api/couple/photo", self.pixels, stranger)[0], 403)
        status, body, _ = self.call("GET", "/api/devices/BIBI-888888/pairing", device="f" * 64)
        self.call("POST", "/app-api/pair", {"code": body.decode()[5:13]}, stranger)
        self.assertEqual(self.call("GET", "/api/devices/BIBI-888888/photo/" + photo, device="f" * 64)[0], 404)
        self.assertEqual(self.call("GET", "/app-api/couple/photo/" + photo, cookie=stranger)[0], 404)
        self.assertEqual(self.call("GET", f"/api/devices/{CODE_A}/album", headers={"X-BIBI-Device-Key": "é"})[0], 401)

    def test_partner_who_started_alone_joins_with_her_keychain(self):
        third, fourth = self.signup("third"), self.signup("fourth")
        self.pair("BIBI-333333", "3" * 64, third)
        self.pair("BIBI-444444", "4" * 64, fourth)
        photo = self.upload(fourth)
        token = self.json("POST", "/app-api/invite", {}, third)["token"]
        self.assertEqual(self.json("POST", "/app-api/join", {"token": token}, fourth)["partnerName"], "third")
        self.assertEqual(len(self.json("GET", "/app-api/couple/status", cookie=third)["devices"]), 2)
        self.assertIn(photo, self.album_lines("BIBI-333333", "3" * 64))
        self.assertEqual(self.call("POST", "/app-api/join", {"token": token}, self.her)[0], 400)

    def test_failed_rename_does_not_publish_photo_or_metadata(self):
        with patch("app.os.replace", side_effect=OSError("fixture failure")):
            status, _, _ = self.call("POST", "/app-api/couple/photo", self.pixels, self.me)
            self.assertEqual(status, 503)
        self.assertFalse(list(self.album.iterdir()))
        with app.ACCOUNTS.connect() as db:
            self.assertEqual(db.execute("SELECT COUNT(*) FROM moment_details").fetchone()[0], 0)

    def test_firmware_release_for_over_the_air_updates(self):
        self.assertEqual(self.call("GET", f"/api/devices/{CODE_A}/firmware")[0], 401)
        self.assertEqual(self.call("GET", f"/api/devices/{CODE_A}/firmware", device=KEY_A)[1], b"NONE\n")
        self.assertEqual(self.call("GET", f"/api/devices/{CODE_A}/firmware.bin", device=KEY_A)[0], 404)
        image = bytes([0xE9]) + bytes(range(256)) * 8
        source = self.data_dir / "upload.bin"
        source.write_bytes(image)
        publish = Path(__file__).with_name("publish_firmware.py")

        def run(build):
            argv = ["publish_firmware.py", str(source), str(build), "--data-dir", str(self.data_dir)]
            with patch("sys.argv", argv):
                exec(compile(publish.read_text(), str(publish), "exec"), {"__name__": "__main__"})
        run(3)
        with self.assertRaises(SystemExit):
            run(3)
        # A keychain waiting for activation can update too.
        self.call("POST", f"/api/devices/{CODE_A}/reset", device=KEY_A, headers={"X-BIBI-Reset": "2" * 32})
        self.assertEqual(self.call("GET", f"/api/devices/{CODE_A}/firmware", device=KEY_A)[1],
                         f"FIRMWARE 3 {len(image)}\n".encode())
        self.assertEqual(self.call("GET", f"/api/devices/{CODE_A}/firmware.bin", device=KEY_A)[1], image)
        (self.data_dir / "firmware" / "bibi-3.bin").write_bytes(image[:-1])
        self.assertEqual(self.call("GET", f"/api/devices/{CODE_A}/firmware", device=KEY_A)[1], b"NONE\n")

    def test_device_reports_firmware_and_stays_online_between_slow_polls(self):
        self.call("GET", f"/api/devices/{CODE_B}/album?display=4", device=KEY_B, headers={"X-BIBI-Firmware": "7"})
        with patch("time.monotonic", return_value=app.DEVICE_SEEN[CODE_B][0] + 30):
            status = self.json("GET", "/app-api/couple/status", cookie=self.me)
        device = next(d for d in status["devices"] if d["code"] == CODE_B)
        self.assertEqual((status["online"], device["online"], device["firmware"], device["holder"]),
                         (True, True, 7, "partner"))


class MigrationTests(BibiTestCase):
    """The single-keychain database of the first BIBI becomes a couple."""

    def build_old_database(self):
        db = sqlite3.connect(self.data_dir / "accounts.sqlite3")
        db.executescript("""
            CREATE TABLE users (id INTEGER PRIMARY KEY, email TEXT UNIQUE NOT NULL, name TEXT NOT NULL,
                                salt BLOB NOT NULL, hash BLOB NOT NULL);
            CREATE TABLE sessions (digest TEXT PRIMARY KEY, user_id INTEGER NOT NULL, expires INTEGER NOT NULL);
            CREATE TABLE devices (code TEXT PRIMARY KEY, owner INTEGER, challenge TEXT,
                                  expires INTEGER NOT NULL DEFAULT 0);
            CREATE TABLE ownership_resets (device TEXT NOT NULL, token TEXT NOT NULL, cutoff TEXT NOT NULL,
                                           UNIQUE(device, token));
            CREATE TABLE device_display_settings (device TEXT NOT NULL, owner INTEGER NOT NULL,
                                                  photo_seconds INTEGER NOT NULL, PRIMARY KEY(device, owner));
            CREATE TABLE device_partners (device TEXT PRIMARY KEY, owner INTEGER NOT NULL, partner INTEGER NOT NULL);
            CREATE TABLE partner_invites (device TEXT PRIMARY KEY, owner INTEGER NOT NULL, digest TEXT NOT NULL,
                                          expires INTEGER NOT NULL);
            CREATE TABLE photo_reactions (device TEXT NOT NULL, version TEXT NOT NULL, kind TEXT NOT NULL,
                                          PRIMARY KEY(device, version));
            CREATE TABLE moment_details (version TEXT PRIMARY KEY, reply_to TEXT,
                unlock_at INTEGER NOT NULL DEFAULT 0, delivered_at INTEGER, announced INTEGER NOT NULL DEFAULT 0);
            CREATE TABLE couple_care (device TEXT NOT NULL, day TEXT NOT NULL, actor INTEGER NOT NULL,
                                      kind TEXT NOT NULL, PRIMARY KEY(device, day, actor, kind));
            CREATE TABLE couple_dates (id INTEGER PRIMARY KEY AUTOINCREMENT, device TEXT NOT NULL,
                title TEXT NOT NULL, starts INTEGER NOT NULL, photo TEXT, announced INTEGER NOT NULL DEFAULT 0);
            CREATE TABLE device_events (id INTEGER PRIMARY KEY AUTOINCREMENT, device TEXT NOT NULL,
                kind TEXT NOT NULL, photo TEXT, seen INTEGER NOT NULL DEFAULT 0, date_id INTEGER);
        """)
        db.executemany("INSERT INTO users(id,email,name,salt,hash) VALUES (?,?,?,?,?)",
                       [(1, "me@example.test", "me", b"", b""), (2, "her@example.test", "her", b"", b"")])
        code = app.LEGACY_CODE
        db.execute("INSERT INTO devices(code,owner) VALUES (?,1)", (code,))
        db.execute("INSERT INTO device_partners VALUES (?,1,2)", (code,))
        db.execute("INSERT INTO device_display_settings VALUES (?,1,30)", (code,))
        db.execute("INSERT INTO ownership_resets VALUES (?,?,'100')", (code, "0" * 32))
        db.execute("INSERT INTO moment_details(version,delivered_at) VALUES ('150',1), ('160',NULL), ('90',1)")
        db.execute("INSERT INTO photo_reactions VALUES (?,'150','laugh')", (code,))
        db.execute("INSERT INTO couple_dates(device,title,starts) VALUES (?,'Годовщина',?)",
                   (code, int(time.time()) + 86400 * 5))
        db.execute("INSERT INTO couple_care VALUES (?,'2026-11-30',1,'feed')", (code,))
        db.commit()
        db.close()
        for version in ("90", "150", "160", "170"):
            (self.album / f"{version}.rgb565").write_bytes(self.pixels)

    def test_old_data_becomes_the_first_couple(self):
        self.build_old_database()
        app.ACCOUNTS.initialize()
        app.ACCOUNTS.initialize()  # Running twice changes nothing.
        app.adopt_legacy_files()
        code, key = app.LEGACY_CODE, app.LEGACY_KEY
        lines = self.album_lines(code, key, 3)
        # 90 was the previous owner's; 170 had no metadata yet and is adopted.
        self.assertEqual(lines[-3:], ["150", "160", "170"])
        self.assertIn("SHOW 30", lines)
        self.assertEqual(self.line(lines, "NEXT"), "NEXT 160")
        with app.ACCOUNTS.connect() as db:
            info = app.ACCOUNTS.couple_of(1)
            self.assertEqual((info["partner"], info["partner_name"]), (2, "her"))
            self.assertEqual(db.execute("SELECT holder FROM devices WHERE code=?", (code,)).fetchone()[0], 2)
            self.assertEqual([tuple(r) for r in db.execute("SELECT user_id, kind FROM reactions")], [(2, "laugh")])
            self.assertEqual(len(couple.dates(db, info["id"])), 1)
            self.assertEqual(self.call("GET", f"/api/devices/{code}/pairing", device=key)[1], b"PAIRED\n")
        self.assertEqual(self.call("GET", f"/api/devices/{code}/album", device="wrong")[0], 401)



class PetTests(CoupleTests):
    def pet(self, code, key, path):
        status, body, _ = self.call("POST", f"/api/devices/{code}/pet/{path}", device=key)
        self.assertEqual(status, 200, body)
        return body.decode()

    def pet_line(self, code, key):
        return self.line(self.album_lines(code, key, 5), "PET").split()[1:]

    def test_old_album_formats_have_no_pet_line(self):
        self.assertIsNone(self.line(self.album_lines(CODE_A, KEY_A, 4), "PET"))
        self.assertEqual(self.pet_line(CODE_A, KEY_A), ["0", "-1", "-1", "-1", "0", "0", "0", "0", "none", "0"])

    def test_keychains_nearby_know_each_other_and_meet(self):
        status, body, _ = self.call("GET", f"/api/devices/{CODE_A}/pet/near", device=KEY_A)
        self.assertEqual(status, 200)
        mine, theirs = body.decode().split()[1:]
        self.assertEqual(len(mine), 12)
        other = self.call("GET", f"/api/devices/{CODE_B}/pet/near", device=KEY_B)[1].decode().split()
        self.assertEqual(other, ["NEAR", theirs, mine])   # each one looks for the other's token
        with patch("app.today", return_value="2099-01-01"):
            tomorrow = self.call("GET", f"/api/devices/{CODE_A}/pet/near", device=KEY_A)[1].decode().split()
        self.assertNotEqual(tomorrow[1], mine)            # a new token every day
        # Both see each other: each keychain's meeting counts once in three hours.
        self.assertEqual(self.pet(CODE_A, KEY_A, "near/meet"), "MET 0\n")
        self.assertEqual(self.pet(CODE_B, KEY_B, "near/meet"), "MET 0\n")
        self.assertTrue(self.pet(CODE_A, KEY_A, "near/meet").startswith("WAIT "))
        with patch("time.time", return_value=time.time() + 3 * 3600 + 1):
            self.assertEqual(self.pet(CODE_B, KEY_B, "near/meet"), "MET 0\n")
        self.assertEqual(self.call("POST", f"/api/devices/{CODE_A}/pet/near/x", device=KEY_A)[0], 400)

    def test_waves_from_keychain_and_web_reach_the_partner(self):
        self.assertEqual(self.pet(CODE_A, KEY_A, "wave"), "OK\n")
        self.assertEqual(self.pet_line(CODE_B, KEY_B)[8], "wave")
        self.assertTrue(self.pet(CODE_A, KEY_A, "wave").startswith("WAIT "))
        self.pet(CODE_B, KEY_B, f"seen/{self.pet_line(CODE_B, KEY_B)[7]}")
        self.assertEqual(self.json("POST", "/app-api/couple/wave", {}, self.me), {"ok": True})
        self.assertEqual(self.pet_line(CODE_B, KEY_B)[8], "wave")
        self.assertEqual(self.pet_line(CODE_A, KEY_A)[8], "none")
        self.assertFalse(self.json("POST", "/app-api/couple/wave", {}, self.me)["ok"])
        # The old pets' addresses are gone.
        for bad in ("gift/5", "score/12", "visit/6", "me/1/3/6/1", "act/0/1", "wave/1"):
            self.assertEqual(self.call("POST", f"/api/devices/{CODE_A}/pet/{bad}", device=KEY_A)[0], 400, bad)
        self.assertEqual(self.call("POST", "/app-api/couple/pets/gift", {}, self.me)[0], 404)

    def test_hero_commands_reach_the_partner_with_a_line(self):
        import hero_lines
        # Without a DeepSeek key the keychain uses its own line.
        with patch.dict(os.environ, {"DEEPSEEK_API_KEY": ""}):
            self.assertEqual(self.pet(CODE_A, KEY_A, "cmd/3"), "CMD -\n")   # Igor kisses Sofa
        self.assertEqual(self.pet_line(CODE_B, KEY_B)[8:], ["cmd", "3"])
        self.assertTrue(self.pet(CODE_A, KEY_A, "cmd/3").startswith("WAIT "))
        self.assertEqual(self.call("POST", f"/api/devices/{CODE_A}/pet/cmd/12", device=KEY_A)[0], 400)
        # The ring of build 24: tickle (8) and heart (9) go through; walk and tea_call (6, 7) only by invitation.
        for value, status in ((14, 400), (17, 200), (19, 200), (20, 400)):
            with patch.object(app.link, "COMMAND_EVERY", 0):
                self.assertEqual(self.call("POST", f"/api/devices/{CODE_A}/pet/cmd/{value}", device=KEY_A)[0], status, value)
        # With DeepSeek: a short line in glyphs the keychain can draw.
        fake = lambda body: {"choices": [{"message": {"content": "«Иди ко мне, солнце! 😊»"}}]}
        with app.ACCOUNTS.connect() as db:
            reply = link.command(db, 1, "other", 2, 21, "2099-01-01", ask_api=fake)
        self.assertEqual(bytes.fromhex(reply.split()[1]).decode(), "Иди ко мне, солнце!")
        self.assertEqual(hero_lines.clean("a" * 80)[-1], "…")
        self.assertIsNone(hero_lines.ask(0, 0, 12, ask_api=lambda body: {}))   # a broken reply

    def test_a_day_pack_of_hero_lines(self):
        import hero_lines
        with patch.dict(os.environ, {"DEEPSEEK_API_KEY": ""}):
            self.assertEqual(self.call("GET", f"/api/devices/{CODE_A}/pet/lines", device=KEY_A)[1], b"NONE\n")
        content = json.dumps({"0-1": ["Чмок!", "Люблю 😘", "x" * 90], "3-0": ["Порядок!"]})
        fake = lambda body: {"choices": [{"message": {"content": content}}]}
        with app.ACCOUNTS.connect() as db:
            reply = link.lines(db, 1, "2099-02-02", ask_api=fake)
            again = link.lines(db, 1, "2099-02-02", ask_api=lambda body: 1 / 0)   # cached for the day
        self.assertEqual(reply, again)
        parsed = [line.split() for line in reply.splitlines()]
        self.assertEqual([(p[1], p[2]) for p in parsed], [("0", "1"), ("0", "1"), ("0", "1"), ("3", "0")])
        self.assertEqual(bytes.fromhex(parsed[1][3]).decode(), "Люблю")
        self.assertIn("Софа", hero_lines.persona())

    def test_invitations_and_surprise_boxes(self):
        # A keychain invites for a walk; the other answers yes; the sender hears it.
        self.assertTrue(self.pet(CODE_A, KEY_A, "invite/2").startswith("INVITED "))
        self.assertEqual(self.pet_line(CODE_B, KEY_B)[8:], ["inv", "2"])
        self.assertTrue(self.pet(CODE_A, KEY_A, "invite/1").startswith("WAIT "))     # one at a time
        self.assertEqual(self.pet(CODE_A, KEY_A, "reply/1"), "GONE\n")              # not one's own
        self.assertEqual(self.pet(CODE_B, KEY_B, "reply/1"), "OK 2 1\n")
        self.assertEqual(self.pet_line(CODE_A, KEY_A)[8:], ["ans", "9"])            # kind 2 * 4 + yes
        self.assertEqual(self.pet(CODE_B, KEY_B, "reply/2"), "GONE\n")              # answered already
        # An old invitation fades and is never a yes.
        self.pet(CODE_A, KEY_A, f"seen/{self.pet_line(CODE_A, KEY_A)[7]}")
        with patch("time.time", return_value=time.time() + 120):
            self.pet(CODE_A, KEY_A, "invite/3")
        with patch("time.time", return_value=time.time() + 120 + 31 * 60):
            self.assertEqual(self.pet(CODE_B, KEY_B, "reply/1"), "GONE\n")
        # The web app sees and answers an invitation from the partner's keychain.
        with patch("time.time", return_value=time.time() + 3 * 3600):
            self.pet(CODE_B, KEY_B, "invite/1")
            web = self.json("GET", "/app-api/couple/moods", cookie=self.me)
            self.assertEqual(web["invite"]["kind"], 1)
            self.assertEqual(self.json("POST", "/app-api/couple/invite/reply", {"answer": 2}, self.me)["reply"], "OK")
        # A surprise box: left, opened, the sender is told.
        self.assertEqual(self.pet(CODE_A, KEY_A, "box/leave"), "OK\n")
        self.assertEqual(self.pet(CODE_B, KEY_B, "box/open"), "OK\n")
        self.assertEqual(self.pet(CODE_B, KEY_B, "box/open"), "GONE\n")
        with app.ACCOUNTS.connect() as db:
            kinds = [r[0] for r in db.execute(f"SELECT kind FROM pet_events WHERE device='{CODE_A}'")]
        self.assertIn("opened", kinds)
        self.assertEqual(self.call("POST", f"/api/devices/{CODE_A}/pet/invite/4", device=KEY_A)[0], 400)

    def test_shared_wallet_rewards_and_shop(self):
        lines = lambda: dict(l.split(" ", 1) for l in
                             self.call("GET", f"/api/devices/{CODE_A}/pet/home", device=KEY_A)[1].decode().splitlines())
        self.assertEqual(lines()["WALLET"], "32")               # 30 to start + 2 for today's look
        self.assertEqual(lines()["WALLET"], "32")               # the look counts once a day
        self.assertEqual(self.pet(CODE_A, KEY_A, "near/meet"), "MET 0\n")
        self.assertEqual(lines()["WALLET"], "37")               # a meeting nearby
        # One purchase, retried with the same operation id, spends once.
        self.assertEqual(self.pet(CODE_A, KEY_A, "buy/15/777"), "POOR 37\n")     # the blanket costs 40
        self.assertEqual(self.pet(CODE_A, KEY_A, "buy/0/778"), "BOUGHT 22\n")
        self.assertEqual(self.pet(CODE_B, KEY_B, "buy/0/778"), "BOUGHT 22\n")   # same op: the same answer
        self.assertEqual(lines()["WALLET"], "22")
        self.assertEqual(lines()["OWN"], "0")
        self.assertEqual(lines()["WORN"], "0:0")                # put on at once
        self.assertEqual(self.pet(CODE_A, KEY_A, "buy/0/779"), "OWNED\n")
        self.assertEqual(self.pet(CODE_A, KEY_A, "wear/1"), "NOT_OWNED\n")
        self.assertEqual(self.pet(CODE_A, KEY_A, "wear/off/0"), "OK\n")
        self.assertEqual(lines()["WORN"], "-")
        self.assertEqual(self.pet(CODE_A, KEY_A, "wear/0"), "OK\n")
        # The second keychain sees the same wallet and things.
        theirs = self.call("GET", f"/api/devices/{CODE_B}/pet/home", device=KEY_B)[1].decode()
        self.assertIn("WALLET 22", theirs)
        self.assertEqual(self.call("POST", f"/api/devices/{CODE_A}/pet/buy/99/1", device=KEY_A)[0], 400)
        for bad in ("wear/abc", "wear/off/x", "box/meet", "buy/0/off"):
            self.assertEqual(self.call("POST", f"/api/devices/{CODE_A}/pet/{bad}", device=KEY_A)[0], 400, bad)

    def test_mobile_shop_updates_both_keychains_and_keeps_legacy_album(self):
        path = "/app-api/couple/home-shop"
        self.assertEqual(self.call("GET", path)[0], 403)
        start = self.json("GET", path, cookie=self.me)
        self.assertEqual(start["coins"], 30)
        self.assertEqual(start["items"][26]["slot"], 3)
        self.assertEqual(self.call("POST", path, {"action": "buy", "item": 26, "op": "x"}, self.me)[0], 400)
        buy = {"action": "buy", "item": 26, "op": "1" * 32}
        self.assertEqual(self.json("POST", path, buy, self.me)["reply"], "BOUGHT")
        self.assertEqual(self.json("POST", path, buy, self.me)["coins"], 10)
        self.assertEqual(self.json("GET", path, cookie=self.her)["owned"], [26])
        for code, key in ((CODE_A, KEY_A), (CODE_B, KEY_B)):
            lines = self.album_lines(code, key, 7)
            self.assertTrue(lines[0].startswith("APT "))
            self.assertEqual(lines[1], "DECOR -1 -1 -1 26 -1 -1 -1 -1")
            self.assertEqual(lines[:1] + lines[2:], self.album_lines(code, key, 6))
        self.assertEqual(self.json("POST", path, {"action": "wear", "item": 27}, self.her)["reply"], "NOT_OWNED")
        self.json("POST", path, {"action": "remove", "item": 27}, self.her)
        self.assertEqual(self.json("GET", path, cookie=self.me)["worn"][3], 26)
        self.assertEqual(self.json("POST", path, {"action": "remove", "item": 26}, self.her)["worn"][3], -1)
        self.assertEqual(self.json("POST", path, {"action": "wear", "item": 26}, self.me)["worn"][3], 26)

    def test_wardrobe_reconnect_updates_both_keychains_and_handles_outfit_slots(self):
        with app.ACCOUNTS.connect() as db:
            db.execute("INSERT INTO home_wallets VALUES (?,?,?)", (1, 250, 0))

        def shared_style(code, key):
            line = self.line(self.album_lines(code, key, 8), "STYLE")
            coins, mask, *worn = line.split()[1:]
            return int(coins), int(mask, 16), list(map(int, worn))

        start = shared_style(CODE_B, KEY_B)
        self.assertEqual(start, (250, 0, [-1] * 14))
        photo = self.upload(self.her)
        path = "/app-api/couple/home-shop"
        for item in (0, 32, 30, 38, 36, 41, 44, 46, 49):
            self.assertEqual(self.json("POST", path, {"action": "buy", "item": item, "op": f"{item:032x}"},
                                       self.me)["reply"], "BOUGHT")
        # The second keychain was idle while all the changes happened.
        new = shared_style(CODE_B, KEY_B)
        self.assertEqual(new, shared_style(CODE_A, KEY_A))
        coins, mask, worn = new
        self.assertEqual(mask, sum(1 << item for item in (0, 32, 30, 38, 36, 41, 44, 46, 49)))
        self.assertEqual(worn, [0, -1, -1, 30, 41, -1, -1, -1, -1, 44, 36, 46, 38, 49])
        self.assertIn(photo, self.album_lines(CODE_A, KEY_A, 8))
        self.assertEqual(self.line(self.album_lines(CODE_B, KEY_B, 7), "DECOR"), "DECOR 0 -1 -1 -1 -1 -1 -1 -1")
        device_home = f"/api/devices/{CODE_B}/pet/home"
        self.assertIn(b"WORN 0:0\n", self.call("GET", device_home, device=KEY_B)[1])
        self.assertIn(b"STYLE ", self.call("GET", device_home + "?wardrobe=2", device=KEY_B)[1])
        self.assertEqual(self.pet(CODE_B, KEY_B, "wear/32"), "OK\n")
        updated = self.json("GET", path, cookie=self.me)
        self.assertEqual((updated["worn"][3], updated["worn"][8], updated["worn"][12]), (-1, 32, 38))
        self.assertEqual(self.pet(CODE_A, KEY_A, "wear/off/13/48"), "OK\n")
        self.assertEqual(shared_style(CODE_B, KEY_B)[2][13], 49)
        self.assertEqual(self.pet(CODE_A, KEY_A, "wear/off/13/49"), "OK\n")
        self.assertEqual(shared_style(CODE_B, KEY_B)[2][13], -1)
        self.assertEqual(self.json("POST", path, {"action": "wear", "item": 49}, self.her)["coins"], coins + 2)

    def test_moods_travel_to_the_partner(self):
        self.assertEqual(self.pet(CODE_A, KEY_A, "mood/3"), "OK\n")
        self.assertEqual(self.pet_line(CODE_B, KEY_B)[8:], ["mood", "3"])
        # The web app sees it as the partner's mood, and can set its own.
        hers = self.json("GET", "/app-api/couple/moods", cookie=self.her)["moods"]
        self.assertEqual((hers["partner"]["mood"], hers["me"]), (3, None))
        self.assertEqual(self.json("POST", "/app-api/couple/mood", {"mood": 2}, self.her),
                         {"ok": True, "delivered": True})
        mine = self.json("GET", "/app-api/couple/moods", cookie=self.me)["moods"]
        self.assertEqual((mine["me"]["mood"], mine["partner"]["mood"]), (3, 2))
        self.assertEqual(self.call("POST", "/app-api/couple/mood", {"mood": 9}, self.her)[0], 400)
        self.assertEqual(self.call("POST", f"/api/devices/{CODE_A}/pet/mood/9", device=KEY_A)[0], 400)
        with patch("time.time", return_value=time.time() + 13 * 3600):   # a mood lasts twelve hours
            self.assertIsNone(self.json("GET", "/app-api/couple/moods", cookie=self.me)["moods"]["me"])

    def test_holding_hands(self):
        self.assertEqual(self.pet(CODE_A, KEY_A, "hand/1"), "HAND 0\n")
        self.assertEqual(self.pet_line(CODE_B, KEY_B)[8], "hand")       # B is called
        self.assertEqual(self.pet(CODE_A, KEY_A, "hand/1"), "HAND 0\n")
        self.assertEqual(self.pet(CODE_B, KEY_B, "hand/1"), "HAND 1\n")
        self.assertEqual(self.pet(CODE_A, KEY_A, "hand/1"), "HAND 1\n")
        with patch("time.time", return_value=time.time() + 10):         # B's report went stale
            self.assertEqual(self.pet(CODE_A, KEY_A, "hand/1"), "HAND 0\n")
        # Letting go clears a call to hold hands that was not answered.
        self.assertEqual(self.pet(CODE_B, KEY_B, "hand/0"), "HAND 1\n")
        with patch("time.time", return_value=time.time() + 60):
            self.assertEqual(self.pet(CODE_B, KEY_B, "hand/1"), "HAND 0\n")
        self.assertEqual(self.pet_line(CODE_A, KEY_A)[8], "hand")
        self.pet(CODE_B, KEY_B, "hand/0")
        self.assertEqual(self.pet_line(CODE_A, KEY_A)[8], "none")
        self.assertEqual(self.call("POST", f"/api/devices/{CODE_A}/pet/hand/2", device=KEY_A)[0], 400)

    def test_heart_taps_reach_the_partner_in_rhythm(self):
        # A taps three times; B's keychain is not on the heart screen, so it is called.
        self.assertEqual(self.pet(CODE_A, KEY_A, "hand/0/1/0/180/420"), "HAND 0\n")
        self.assertEqual(self.pet_line(CODE_B, KEY_B)[8], "tap")
        # B opens the heart and gets A's rhythm; old firmware reads only "HAND 0".
        self.assertEqual(self.pet(CODE_B, KEY_B, "hand/0"), "HAND 0 1 0 180 420\n")
        # B answers (and still hears A's last taps); A hears B's.
        self.assertEqual(self.pet(CODE_B, KEY_B, "hand/1/7/0/250"), "HAND 0 1 0 180 420\n")
        self.assertEqual(self.pet(CODE_A, KEY_A, "hand/0"), "HAND 1 7 0 250\n")
        with patch("time.time", return_value=time.time() + 30):   # stale taps are not replayed
            self.assertEqual(self.pet(CODE_A, KEY_A, "hand/0"), "HAND 0\n")
        # Limits: at most 8 taps, gaps up to 3 s.
        self.assertEqual(self.call("POST", f"/api/devices/{CODE_A}/pet/hand/0/2/0/3001", device=KEY_A)[0], 400)
        self.assertEqual(self.call("POST", f"/api/devices/{CODE_A}/pet/hand/0/2/" + "/".join(["10"] * 9),
                                   device=KEY_A)[0], 400)

    def test_a_drawing_becomes_a_photo_for_the_partner(self):
        import struct
        stroke = struct.pack("<BH", 2, 3) + struct.pack("<HHHHHH", 100, 100, 200, 120, 300, 300)
        status, body, _ = self.call("POST", f"/api/devices/{CODE_A}/pet/drawing", b"BD\x01" + stroke, device=KEY_A)
        self.assertEqual((status, body), (200, b"OK\n"))
        version = self.line(self.album_lines(CODE_B, KEY_B), "NEXT").split()[1]
        self.assertNotEqual(version, "0")
        pixels = (app.ALBUM_DIR / f"{version}.rgb565").read_bytes()
        at = lambda x, y: pixels[(y * 466 + x) * 2:(y * 466 + x) * 2 + 2]
        self.assertEqual(at(10, 10), b"\x00\x00")              # black background
        self.assertEqual(at(200, 120), bytes([0xF0, 0xFA]))      # pink #FF5E87 in RGB565 (0xFAF0)
        self.assertEqual(at(250, 210), at(200, 120))             # the line between the points
        photos = self.json("GET", "/app-api/couple/moments", cookie=self.her)["photos"]
        self.assertEqual(photos[0]["sender"], "partner")
        for bad in (b"BD\x02" + stroke, b"BD\x01" + struct.pack("<BH", 9, 1) + struct.pack("<HH", 1, 1),
                    b"BD\x01" + struct.pack("<BH", 0, 1) + struct.pack("<HH", 466, 1), b"BD\x01",
                    b"BD\x01" + stroke[:-2]):
            self.assertEqual(self.call("POST", f"/api/devices/{CODE_A}/pet/drawing", bad, device=KEY_A)[0], 400)

if __name__ == "__main__":
    unittest.main()
