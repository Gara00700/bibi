#!/usr/bin/env python3
"""Publish a BIBI firmware image for over-the-air updates.

Usage (on the VPS, as a user that can write the API data directory):

    sudo -u bibi-api python3 /opt/bibi-api/publish_firmware.py firmware.bin 3

The build number must match BIBI_FIRMWARE_BUILD compiled into that image and
must be higher than the published one. A device installs the image when the
published build is newer than its own. To undo a bad release, rebuild the
previous source with a higher build number and publish that.
"""

import argparse
import hashlib
import json
import os
import sys
import tempfile
from pathlib import Path

ESP_IMAGE_MAGIC = 0xE9
# Each OTA slot in firmware/partitions.csv is 0x3F0000 bytes.
MAX_IMAGE_BYTES = 0x3F0000


def write_atomic(path: Path, data: bytes):
    fd, temp = tempfile.mkstemp(prefix=".publish-", dir=path.parent)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
        os.chmod(temp, 0o640)
        os.replace(temp, path)
    finally:
        Path(temp).unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("image", type=Path, help="application .bin built by PlatformIO")
    parser.add_argument("build", type=int, help="BIBI_FIRMWARE_BUILD of this image")
    parser.add_argument("--if-newer", action="store_true",
                        help="exit quietly when this build is already published (automatic releases)")
    parser.add_argument("--data-dir", type=Path,
                        default=Path(os.environ.get("BIBI_DATA_DIR", "/var/lib/bibi-api")))
    args = parser.parse_args()

    image = args.image.read_bytes()
    if not image or image[0] != ESP_IMAGE_MAGIC:
        sys.exit("Not an ESP32 application image. Use .pio/build/bibi/firmware.bin.")
    if len(image) > MAX_IMAGE_BYTES:
        sys.exit(f"Image is {len(image)} bytes, the OTA slot holds {MAX_IMAGE_BYTES}.")
    if not 0 < args.build < 2**31:
        sys.exit("Build number must be a positive 31-bit integer.")

    folder = args.data_dir / "firmware"
    folder.mkdir(parents=True, exist_ok=True)
    manifest_path = folder / "manifest.json"
    try:
        current = json.loads(manifest_path.read_text())["build"]
    except (OSError, ValueError, KeyError):
        current = 0
    if args.build <= current:
        if args.if_newer:
            print(f"Build {current} is already published; nothing to do.")
            return
        sys.exit(f"Build {args.build} is not newer than the published build {current}.")

    name = f"bibi-{args.build}.bin"
    write_atomic(folder / name, image)
    manifest = {"build": args.build, "size": len(image), "file": name,
                "sha256": hashlib.sha256(image).hexdigest()}
    write_atomic(manifest_path, json.dumps(manifest, indent=2).encode() + b"\n")
    for old in folder.glob("bibi-*.bin"):
        if old.name != name:
            old.unlink()
    print(f"Published build {args.build}: {len(image)} bytes, sha256 {manifest['sha256']}")


if __name__ == "__main__":
    main()
