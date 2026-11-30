#!/usr/bin/env python3
"""Builds fake application binaries and .fota images for the host tests."""
import os
import random
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PACK = os.path.join(HERE, "..", "tools", "fota_pack.py")
OUT = os.path.join(HERE, "build")
LOAD = 0x08020000
KEY = "bench-test-key"


def fake_app(version, hw_id, size, seed):
    rnd = random.Random(seed)
    body = bytearray(rnd.getrandbits(8) for _ in range(size))
    struct.pack_into("<II", body, 0, 0x20020000, LOAD + 0x1C1)      # SP, reset vector
    info = struct.pack("<IIIIII", 0x41544F46, 0x4F464E49, version, hw_id, LOAD, 0)
    body[0x400:0x400 + len(info)] = info
    return bytes(body)


def pack(name, app, *extra):
    path = os.path.join(OUT, name + ".bin")
    with open(path, "wb") as f:
        f.write(app)
    subprocess.check_call([sys.executable, PACK, path, "-o", os.path.join(OUT, name + ".fota")]
                          + list(extra), stdout=subprocess.DEVNULL)


def main():
    os.makedirs(OUT, exist_ok=True)
    v = lambda a, b, c: (a << 24) | (b << 16) | c
    pack("v11", fake_app(v(1, 1, 0), 0x42, 150_003, 1), "--key", KEY)
    pack("v12", fake_app(v(1, 2, 0), 0x42, 201_731, 2), "--key", KEY)
    pack("bad_key", fake_app(v(1, 3, 0), 0x42, 40_000, 3), "--key", "some other key")
    pack("other_board", fake_app(v(1, 3, 0), 0x43, 40_000, 4), "--key", KEY)
    pack("corrupt", fake_app(v(1, 3, 0), 0x42, 60_000, 5), "--key", KEY)
    path = os.path.join(OUT, "corrupt.fota")
    data = bytearray(open(path, "rb").read())
    data[30_000] ^= 0x55                        # one flipped byte in the firmware
    open(path, "wb").write(data)


if __name__ == "__main__":
    main()
