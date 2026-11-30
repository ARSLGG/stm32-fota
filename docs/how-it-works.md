# How it works

[Türkçe](how-it-works.tr.md)

## Update image

`fota_pack.py` turns `app.bin` into `app.fota`: a 128 byte header followed
by the unchanged binary. All fields are little endian.

| Offset | Size | Field | |
|---|---|---|---|
| 0 | 4 | magic | `"FOTA"` |
| 4 | 2 | hdr_size | 128 |
| 6 | 2 | hdr_ver | 1 |
| 8 | 4 | fw_version | major << 24 \| minor << 16 \| patch |
| 12 | 4 | fw_size | bytes after the header |
| 16 | 4 | load_addr | must equal `FOTA_APP_ADDR` |
| 20 | 4 | hw_id | must equal `FOTA_HW_ID` |
| 24 | 4 | flags | bit 0: signed |
| 28 | 4 | build_time | unix time |
| 32 | 4 | fw_crc32 | CRC-32 (zlib) of the firmware |
| 36 | 32 | sha256 | SHA-256 of the firmware |
| 68 | 32 | hmac | HMAC-SHA256(key, bytes 0..67) |
| 100 | 24 | reserved | zero |
| 124 | 4 | hdr_crc32 | CRC-32 of bytes 0..123 |

The HMAC covers the SHA-256 of the firmware, so one HMAC check on the
header plus one SHA-256 pass over the downloaded data authenticates the
whole image.

`fota_pack.py` finds the version, board id and load address in the
binary itself: `fota.c` places a 24 byte block starting with `FOTAINFO`
in the application. Build a new version by changing `FOTA_FW_VERSION`,
nothing else to keep in sync. `--version`, `--hw-id` and `--load-addr`
override it if you need to.

## Boot record

Two erase units in internal flash (`FOTA_META_A`, `FOTA_META_B`) hold the
updater state. Each save appends a 448 byte record with a sequence number
and a CRC to the current area. When the area is full, the other one is
erased and the record goes there. At start-up the record with the highest
sequence number and a valid CRC wins. A power cut while a record is being
written leaves a record with a bad CRC, and the previous one is used.

A record holds the state, download offset, copy progress, trial boot
count, status flags and the headers of the downloaded, installed and
backed-up images.

## States

![Update states](img/states.svg)

**Download** (application). `fota_check()` fetches the 128 byte header
with an HTTP Range request and checks magic, header CRC, HMAC, board id,
load address, size and version. `fota_download()` then streams the image
into the download slot. Every `FOTA_SAVE_STEP` bytes the offset is saved
in the boot record. After a reset or a dropped connection it continues
from the saved offset with `Range: bytes=N-`. Data that was written after
the last save but before the cut is compared instead of re-programmed;
if a block turns out half written, that one erase unit is downloaded
again. At the end the SHA-256 of the slot is checked against the header,
and only then the state becomes READY.

**Install** (bootloader). On the next reset the bootloader verifies the
download slot again, copies the running firmware to the backup slot if
there is one, and copies the new firmware into the application region
one erase unit at a time, saving progress after each unit. A power cut
during the copy resumes at the last saved unit. The copy is read back and
its CRC compared before the state moves to TRIAL.

**Trial**. Each boot in TRIAL increments a counter. The application calls
`fota_confirm()` when it is satisfied that the new firmware works, which
moves the state to IDLE. If the counter passes `FOTA_MAX_TRIAL_BOOTS`
first, the bootloader copies the backup back (RESTORING, same resumable
copy) and the application sees `FOTA_STATUS_ROLLED_BACK`. Without a
backup slot the new firmware keeps running and `FOTA_STATUS_UNCONFIRMED`
is set.

A trial boot only counts when the bootloader runs, so a firmware that
hangs without resetting is never rolled back. Turn on `FOTA_BOOT_IWDG` to
make a hang a reset.

**No valid application** (vector check fails, or CRC check fails with
`FOTA_BOOT_VERIFY_APP`). The bootloader tries the backup, then the
download slot if it holds a complete verified image, then calls
`fota_boot_failed()`.

## Server side

Any HTTP/1.1 server that answers Range requests with `206 Partial
Content` works: nginx, Apache, Caddy, S3 and most CDNs. The client also
accepts a plain `200` and skips to the offset it needs, which costs
bandwidth on resume but works. It follows up to two redirects. Requests
go out with `Connection: keep-alive` so the server does not close the
socket while the module still holds unread data; the client reads by
`Content-Length` and closes the connection itself. Chunked transfer
encoding is not supported; servers do not use it for static files.

`tools/fota_server.py` is a small server for the bench. `--rate` limits
the speed and `--drop N` closes every response after N bytes, which is
how the resume path is tested.

Put the image at a fixed URL (`.../latest.fota`) and replace the file to
publish a new version. Devices compare the version in the header with
their own and download only when it is newer
(`FOTA_ALLOW_DOWNGRADE 1` accepts any different version).

## Security

- Images are authenticated with HMAC-SHA256 and the key in
  `FOTA_HMAC_KEY`, which `fota_pack.py --config` reads from the same file. Without the key nobody can produce
  an image the device accepts, whether the transport is HTTP or HTTPS.
- The key is stored in the application flash. Someone with physical
  access and a debugger can read it unless you enable read-out
  protection (RDP level 1) in the option bytes. Use one key per product
  line, not one for everything you build.
- An HMAC is a shared secret, not a signature. I chose it for 1.0
  because it keeps the bootloader small and needs no extra library. If
  you need devices that cannot be used to create images even when one is
  opened up, you need an Ed25519 or ECDSA signature check. That is on my
  list for a later version.
- HTTPS (ESP-AT and Quectel) encrypts the transfer but does not check
  the server certificate. It hides the firmware from the network; the
  HMAC is what makes it trustworthy.
- The firmware is not encrypted on the server. Do not use this as a way
  to keep a binary secret.
