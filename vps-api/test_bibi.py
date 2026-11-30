import io
import json
import os
from pathlib import Path
import tempfile
import time
import unittest
from unittest.mock import patch

with patch.dict(os.environ, {"BIBI_DEVICE_KEY": "test-device-key"}):
    import app


class BibiFlowTests(unittest.TestCase):
    def setUp(self):
        folder = self.enterContext(tempfile.TemporaryDirectory())
        self.album = Path(folder) / "album"
        self.album.mkdir()
        self.enterContext(patch.multiple(
            app, ALBUM_DIR=self.album, ACCOUNTS=app.Accounts(Path(folder) / "accounts.sqlite3"),
            DEVICE_HEARTBEAT=0, DEVICE_FIRMWARE=None, FIRMWARE_DIR=Path(folder) / "firmware",
        ))
        self.data_dir = Path(folder)
        app.ACCOUNTS.initialize()
        self.api = f"/api/devices/{app.DEVICE_CODE}"
        self.web = f"/app-api/devices/{app.DEVICE_CODE}"
        self.pixels = bytes(app.PHOTO_BYTES)
        self.owner = self.signup("owner")
        self.partner = self.signup("partner")
        self.guest = self.signup("guest")
        _, body, _ = self.call("GET", self.api + "/pairing", device=True)
        self.assertEqual(self.call("POST", "/app-api/pair", {"code": body.decode()[5:13]}, self.owner)[0], 200)
        invite = self.json("POST", "/app-api/invite", {}, self.owner)["token"]
        self.assertEqual(self.call("POST", "/app-api/join", {"token": invite}, self.partner)[0], 200)
        self.assertEqual(self.call("POST", "/app-api/join", {"token": invite}, self.guest)[0], 400)

    def call(self, method, path, data=None, cookie=None, *, device=False, headers=None):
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
            handler.headers["X-BIBI-Device-Key"] = app.DEVICE_KEY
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

    def upload(self, headers=None):
        return self.json("POST", self.web + "/photo", self.pixels, self.partner, headers=headers)["version"]

    def device_album(self):
        status, body, _ = self.call("GET", self.api + "/album?display=3", device=True)
        self.assertEqual(status, 200)
        return body.decode().splitlines()

    def test_photo_queue_fifo_and_compatibility(self):
        first, second = self.upload(), self.upload()
        self.assertEqual(self.device_album()[1], f"NEXT {first}")
        self.assertEqual(self.call("POST", self.api + "/delivered/" + first, device=True)[0], 200)
        self.assertEqual(self.device_album()[1], f"NEXT {second}")
        self.call("POST", self.api + "/delivered/" + second, device=True)
        self.assertEqual(self.device_album()[1], "NEXT 0")
        self.assertEqual(self.call("GET", self.api + "/album", device=True)[1],
                         f"{first}\n{second}\n".encode())
        old = self.call("GET", self.api + "/album?display=2", device=True)[1].decode().splitlines()
        self.assertEqual(old[1], "SHOW 10")

    def test_surprise_and_reply_are_private_until_opened(self):
        parent = self.upload()
        unlock = int(time.time()) + 30
        surprise = self.upload({"X-BIBI-Reply": parent, "X-BIBI-Unlock": str(unlock)})
        self.assertNotIn(surprise, self.device_album()[3:])
        self.assertEqual(self.call("GET", self.web + "/photo/" + surprise, cookie=self.partner)[0], 404)
        self.call("POST", self.api + "/delivered/" + surprise, device=True)
        photos = self.json("GET", self.web + "/moments", cookie=self.owner)["photos"]
        self.assertEqual(photos[0]["replyTo"], parent)
        self.assertTrue(photos[0]["locked"])
        self.assertFalse(photos[0]["delivered"])
        with patch("time.time", return_value=unlock + 1):
            state = self.device_album()[0].split()
            self.assertEqual(state[4:], ["surprise", surprise])
            self.assertEqual(self.call("GET", self.api + "/photo/" + surprise, device=True)[1], self.pixels)
            self.call("POST", self.api + "/seen/" + state[3], device=True)
            self.assertEqual(self.device_album()[0].split()[4], "none")

    def test_date_removal_cancels_pending_device_event(self):
        photo = self.upload()
        response = self.json("POST", self.web + "/together", {
            "action": "date", "title": "Встреча", "starts": int(time.time()) - 2, "photo": photo,
        }, self.owner)
        self.assertEqual(self.device_album()[0].split()[4:], ["date", photo])
        self.json("POST", self.web + "/together", {
            "action": "remove_date", "id": response["dates"][0]["id"],
        }, self.partner)
        self.json("POST", self.web + "/together", {"action": "heart"}, self.partner)
        self.assertEqual(self.device_album()[0].split()[4:], ["heart", "0"])

    def test_missing_media_does_not_block_notifications(self):
        unlock = int(time.time()) + 30
        surprise = self.upload({"X-BIBI-Unlock": str(unlock)})
        with patch("time.time", return_value=unlock + 1):
            self.assertEqual(self.device_album()[0].split()[4:], ["surprise", surprise])
            (self.album / f"{surprise}.rgb565").unlink()
            self.json("POST", self.web + "/together", {"action": "heart"}, self.partner)
            self.assertEqual(self.device_album()[0].split()[4:], ["heart", "0"])

    def test_care_requires_two_people_and_reaction_is_shared(self):
        photo = self.upload()
        self.json("POST", self.web + "/together", {"action": "feed"}, self.owner)
        both = self.json("POST", self.web + "/together", {"action": "play"}, self.partner)
        self.assertEqual(both["care"]["people"], 2)
        event = self.device_album()[0].split()
        self.assertEqual(event[4], "dog")
        self.call("POST", self.api + "/seen/" + event[3], device=True)
        self.json("POST", self.web + "/together", {"action": "feed"}, self.owner)
        self.assertEqual(self.device_album()[0].split()[4], "none")
        for kind in app.REACTIONS:
            self.assertEqual(self.call("POST", f"{self.api}/reaction/{photo}/{kind}", device=True)[0], 200)
            self.assertEqual(self.json("GET", self.web + "/moments", cookie=self.partner)["photos"][0]["reaction"], kind)

    def test_access_reset_and_invalid_authentication(self):
        self.assertEqual(self.call("GET", self.api + "/album", headers={"X-BIBI-Device-Key": "é"})[0], 401)
        self.assertEqual(self.call("GET", self.web + "/moments", cookie=self.guest)[0], 403)
        self.assertEqual(self.call("POST", self.web + "/display", {"photoDisplaySeconds": 5}, self.partner)[0], 403)
        self.assertEqual(self.call("POST", self.web + "/together", {
            "action": "remove_date", "id": 2**70,
        }, self.owner)[0], 400)
        self.upload()
        self.assertEqual(self.call("POST", self.api + "/reset", device=True,
                                  headers={"X-BIBI-Reset": "1" * 32})[0], 200)
        self.assertEqual(self.call("GET", self.web + "/moments", cookie=self.partner)[0], 403)
        self.assertEqual(self.call("GET", self.api + "/album", device=True)[0], 403)
        self.assertEqual(len(list(self.album.glob("*.rgb565"))), 1)

    def test_failed_rename_does_not_publish_photo_or_metadata(self):
        with patch("app.os.replace", side_effect=OSError("fixture failure")):
            status, _, _ = self.call("POST", self.web + "/photo", self.pixels, self.partner)
            self.assertEqual(status, 503)
        self.assertFalse(list(self.album.iterdir()))
        with app.ACCOUNTS.connect() as db:
            self.assertEqual(db.execute("SELECT COUNT(*) FROM moment_details").fetchone()[0], 0)

    def test_firmware_release_for_over_the_air_updates(self):
        self.assertEqual(self.call("GET", self.api + "/firmware")[0], 401)
        self.assertEqual(self.call("GET", self.api + "/firmware", device=True)[1], b"NONE\n")
        self.assertEqual(self.call("GET", self.api + "/firmware.bin", device=True)[0], 404)

        image = bytes([0xE9]) + bytes(range(256)) * 8
        source = self.data_dir / "upload.bin"
        source.write_bytes(image)
        publish = Path(__file__).with_name("publish_firmware.py")
        def run(build):
            argv = ["publish_firmware.py", str(source), str(build), "--data-dir", str(self.data_dir)]
            with patch("sys.argv", argv):
                namespace = {"__name__": "__main__"}
                exec(compile(publish.read_text(), str(publish), "exec"), namespace)
        run(3)
        with self.assertRaises(SystemExit):
            run(3)

        # A device that is still waiting for activation can update too.
        self.call("POST", self.api + "/reset", device=True, headers={"X-BIBI-Reset": "2" * 32})
        status, body, _ = self.call("GET", self.api + "/firmware", device=True)
        self.assertEqual((status, body), (200, f"FIRMWARE 3 {len(image)}\n".encode()))
        self.assertEqual(self.call("GET", self.api + "/firmware.bin", device=True)[1], image)
        self.assertEqual(self.call("GET", self.api + "/firmware.bin")[0], 401)

        (self.data_dir / "firmware" / "bibi-3.bin").write_bytes(image[:-1])
        self.assertEqual(self.call("GET", self.api + "/firmware", device=True)[1], b"NONE\n")

    def test_device_reports_firmware_and_stays_online_between_slow_polls(self):
        self.call("GET", self.api + "/album?display=3", device=True, headers={"X-BIBI-Firmware": "7"})
        with patch("time.monotonic", return_value=app.DEVICE_HEARTBEAT + 30):
            status = self.json("GET", self.web + "/status", cookie=self.owner)
        self.assertEqual((status["online"], status["firmware"]), (True, 7))


if __name__ == "__main__":
    unittest.main()
