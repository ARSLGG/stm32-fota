#!/usr/bin/env python3
"""
fota_pack.py - turn an application .bin into a .fota update image.

    python3 tools/fota_pack.py build/app.bin --config path/to/fota_config.h

The key is read from FOTA_HMAC_KEY in fota_config.h, so the device and the
image can never use different keys. --key, --key-file or the FOTA_HMAC_KEY
environment variable work too.

Version, board id and load address are read from the fota_app_info block
that the library embeds in every application, so they always match the
firmware. Override them with --version / --hw-id / --load-addr if needed.
"""
import argparse
import hashlib
import hmac
import os
import re
import struct
import sys
import time
import zlib

HDR_FMT = "<IHHIIIIIII32s32s24sI"
HDR_SIZE = 128
MAGIC = 0x41544F46            # "FOTA"
HDR_VER = 1
FLAG_HMAC = 0x01
INFO_MAGIC = struct.pack("<II", 0x41544F46, 0x4F464E49)   # "FOTAINFO"

assert struct.calcsize(HDR_FMT) == HDR_SIZE


def parse_version(text):
    parts = [int(p) for p in text.split(".")]
    if len(parts) != 3 or not (0 <= parts[0] < 256 and 0 <= parts[1] < 256 and 0 <= parts[2] < 65536):
        raise argparse.ArgumentTypeError("version must look like 1.4.2")
    return (parts[0] << 24) | (parts[1] << 16) | parts[2]


def version_str(v):
    return "%d.%d.%d" % (v >> 24, (v >> 16) & 0xFF, v & 0xFFFF)


def find_app_info(fw):
    pos = fw.find(INFO_MAGIC)
    if pos < 0 or pos + 24 > len(fw):
        return None
    if fw.find(INFO_MAGIC, pos + 1) >= 0:
        sys.exit("error: more than one fota_app_info block in the binary")
    version, hw_id, load_addr = struct.unpack_from("<III", fw, pos + 8)
    return version, hw_id, load_addr


def build(fw, version, hw_id, load_addr, key, build_time):
    sha = hashlib.sha256(fw).digest()
    crc = zlib.crc32(fw) & 0xFFFFFFFF
    flags = FLAG_HMAC if key else 0

    def pack(mac, hdr_crc):
        return struct.pack(HDR_FMT, MAGIC, HDR_SIZE, HDR_VER, version, len(fw), load_addr,
                           hw_id, flags, build_time, crc, sha, mac, bytes(24), hdr_crc)

    signed_part = pack(bytes(32), 0)[:68]
    mac = hmac.new(key, signed_part, hashlib.sha256).digest() if key else bytes(32)
    hdr = pack(mac, 0)
    hdr = pack(mac, zlib.crc32(hdr[:124]) & 0xFFFFFFFF)
    return hdr + fw


def key_from_config(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    m = re.search(r'^[ \t]*#[ \t]*define[ \t]+FOTA_HMAC_KEY[ \t]+"((?:[^"\\\n]|\\.)*)"', text, re.M)
    if not m:
        sys.exit("error: FOTA_HMAC_KEY not found in %s" % path)
    return m.group(1).encode().decode("unicode_escape").encode("latin-1")


def main():
    ap = argparse.ArgumentParser(description="Build a stm32-fota update image")
    ap.add_argument("bin", help="application binary (objcopy -O binary)")
    ap.add_argument("-o", "--output", help="output file, default <bin>.fota")
    ap.add_argument("--version", type=parse_version, help="override the version, e.g. 1.4.2")
    ap.add_argument("--hw-id", type=lambda s: int(s, 0), help="override the board id")
    ap.add_argument("--load-addr", type=lambda s: int(s, 0), help="override the load address")
    ap.add_argument("--config", help="fota_config.h to read FOTA_HMAC_KEY from")
    ap.add_argument("--key", help="HMAC key (or set FOTA_HMAC_KEY in the environment)")
    ap.add_argument("--key-file", help="read the HMAC key from a file")
    ap.add_argument("--no-key", action="store_true", help="build an unsigned image")
    args = ap.parse_args()

    with open(args.bin, "rb") as f:
        fw = f.read()
    if not fw:
        sys.exit("error: %s is empty" % args.bin)
    if fw[:4] == b"\x7fELF":
        sys.exit("error: this is an ELF file, convert it first: arm-none-eabi-objcopy -O binary app.elf app.bin")

    info = find_app_info(fw)
    version, hw_id, load_addr = info if info else (None, None, None)
    if args.version is not None:
        version = args.version
    if args.hw_id is not None:
        hw_id = args.hw_id
    if args.load_addr is not None:
        load_addr = args.load_addr
    if version is None or hw_id is None or load_addr is None:
        sys.exit("error: fota_app_info not found in the binary (is fota.c linked in?). "
                 "Pass --version, --hw-id and --load-addr.")

    key = None
    if args.config:
        key = key_from_config(args.config)
    elif args.key_file:
        with open(args.key_file, "rb") as f:
            key = f.read().strip()
    elif args.key:
        key = args.key.encode()
    elif os.environ.get("FOTA_HMAC_KEY"):
        key = os.environ["FOTA_HMAC_KEY"].encode()
    if key is None and not args.no_key:
        sys.exit("error: no key given. Use --config, --key, --key-file, FOTA_HMAC_KEY, or --no-key")

    sp, pc = struct.unpack_from("<II", fw, 0)
    if not (pc & 1) or not (load_addr < pc < load_addr + len(fw)):
        sys.exit("error: reset vector 0x%08X is outside the image. Is FLASH in the "
                 "linker script set to 0x%08X?" % (pc, load_addr))

    out = args.output or os.path.splitext(args.bin)[0] + ".fota"
    image = build(fw, version, hw_id, load_addr, key, int(time.time()))
    with open(out, "wb") as f:
        f.write(image)

    print("%s: version %s, board 0x%08X, load 0x%08X, %d bytes, %s" % (
        out, version_str(version), hw_id, load_addr, len(fw),
        "signed" if key else "UNSIGNED"))


if __name__ == "__main__":
    main()
