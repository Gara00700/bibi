"""Pack the Bibi v1 front and print-oriented back binary STL meshes for WebGL."""
import struct
import sys
from pathlib import Path


def triangles(path):
    data = path.read_bytes()
    count, = struct.unpack_from("<I", data, 80)
    if len(data) != 84 + 50 * count:
        raise ValueError(f"{path} is not a binary STL")
    return struct.iter_unpack("<12fH", data[84:])


def encode(mesh, rear=False):
    for nx, ny, nz, *coords in mesh:
        if rear:
            nx, nz = -nx, -nz
        normal = tuple(round(v * 32767) for v in (nx, ny, nz))
        for index in (0, 3, 6):
            x, y, z = coords[index:index + 3]
            if rear:
                x, z = -x, 24.4 - z
            yield struct.pack("<6h", round(x * 100), round(y * 100), round(z * 100), *normal)


if __name__ == "__main__":
    front, back, output = map(Path, sys.argv[1:])
    front_data = b"".join(encode(triangles(front)))
    rear_data = b"".join(encode(triangles(back), rear=True))
    output.write_bytes(struct.pack("<I", len(front_data) // 12) + front_data + rear_data)
