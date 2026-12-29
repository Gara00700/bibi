#!/bin/zsh
set -e
cd "${0:A:h}"
viewer=viewer.py
python3 "$viewer" --build-only
python3 - <<'PY'
import os
from pathlib import Path
import socket

socket_path = Path("/private/tmp") / f"bibi-preview-{os.getuid()}" / "viewer.sock"
try:
    with socket.socket(socket.AF_UNIX) as peer:
        peer.settimeout(1)
        peer.connect(str(socket_path))
        peer.sendall(b"close")
except (FileNotFoundError, ConnectionRefusedError):
    pass
PY
python3 "$viewer" --device sofa &
exec python3 "$viewer" --device igor
