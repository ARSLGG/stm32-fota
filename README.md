# stm32-fota

[Türkçe](README.tr.md)

A bootloader and over-the-air update library for STM32. I wrote it so a
board that is already installed somewhere can get new firmware over
GSM/LTE, Wi-Fi or Ethernet, without anyone going out to it with a
programmer. It is plain C99 on top of the ST HAL. Every setting lives in
one header, and it needs no RTOS or TCP/IP stack.

- The application keeps running while the image downloads over HTTP
  Range requests.
- If the connection drops or the power goes, it carries on from where it
  stopped. That holds for the download and for the install.
- The download slot can be in internal flash or on an external SPI NOR
  chip (W25Qxx and compatibles, up to 512 Mbit).
- There is an optional backup slot. If a new firmware never confirms
  itself, the bootloader puts the old one back.
- Images are signed with HMAC-SHA256. Board id and version are checked
  before a single byte is written to flash.

| Link | Modules | Driver |
|---|---|---|
| 2G | SIMCom SIM800, SIM800L, SIM800C, SIM900 | `FOTA_NET_SIM800` |
| LTE | SIMCom SIM7600, SIM7000, A7600, A7670 | `FOTA_NET_SIM7600` |
| LTE, LTE-M, NB-IoT | Quectel EC21, EC25, EG91, EC200U, EC600, EC800, BG95, BG96, BG77 | `FOTA_NET_QUECTEL` |
| Wi-Fi | ESP32, ESP32-C3, ESP8266 with Espressif ESP-AT | `FOTA_NET_ESPAT` |
| Ethernet | WIZnet W5500 (with its own DHCP and DNS client) | `FOTA_NET_W5500` |
| anything else | your own `send` / `recv` (LwIP, another modem) | `FOTA_NET_NONE` |

STM32 families: F0, F1, F2, F3, F4, F7, G0, G4, H7, L0, L1, L4, WB.

## Status

Version 1.0.0. The `tests/` folder holds an automated test suite that
runs the whole update path:

- the SIM800, SIM7600, Quectel and ESP-AT drivers, and both slot types
  (internal flash and W25Q)
- power cuts during download and install, and dropped connections
- wrong keys, images for another board, rollback

The STM32CubeIDE example projects build without warnings with the GNU Arm
toolchain. Bug reports and pull requests are welcome.

## How it fits together

![System overview](docs/img/system.svg)

The application downloads and the bootloader installs. Everything the
bootloader needs (image check, boot record, storage, the HAL port) is
shared code; the network part is only built into the application.

![Software layers](docs/img/layers.svg)

The image format and what happens on each kind of failure are in
[docs/how-it-works.md](docs/how-it-works.md).

## Examples

`examples/cubeide/` holds ready STM32CubeIDE projects, a bootloader and
an application for each board:

- STM32F407VG with SIM7600 and W25Q
- STM32F411 "Black Pill" with W5500

Import them, flash both, and send the first update. The steps are in
[examples/cubeide/README.md](examples/cubeide/README.md).

`examples/f103rc-esp-at` and `examples/g474-quectel-w25q` hold
configurations for other families.

## Quick start

1. Copy `fota/fota_config_template.h` into your project as
   `fota_config.h` and fill it in. Everything goes in this one file:
   - flash layout
   - module and pins
   - APN or Wi-Fi credentials
   - update URL and key

   Layouts for common parts are in
   [docs/memory-layout.md](docs/memory-layout.md). Pin tables for every
   module are in [docs/wiring.md](docs/wiring.md).

2. Make a bootloader project. It needs:
   - a CubeMX project for the same MCU
   - the `fota/` folder
   - `-DFOTA_BOOTLOADER`
   - flash origin at `FOTA_BOOT_ADDR`

   Then in `main()`:

   ```c
   HAL_Init();
   MX_GPIO_Init();
   MX_SPI1_Init();     /* only if a slot is on W25Q */
   fota_boot();
   ```

3. In your application:
   - add `fota/` and `fota/net/`
   - set flash origin to `FOTA_APP_ADDR`
   - set `VECT_TAB_OFFSET` (see [docs/porting.md](docs/porting.md))

   Then:

   ```c
   #include "fota.h"

   int main(void)
   {
       /* CubeMX init ... */
       fota_init();
       if (fota_is_trial() && my_selftest_passed())
           fota_confirm();

       for (;;) {
           /* ... */
           if (time_to_check_for_updates()) {
               int r = fota_update(FOTA_UPDATE_URL, NULL);   /* resets when an update was downloaded */
               if (r < 0)
                   printf("update: %s\r\n", fota_strerror(r));
           }
       }
   }
   ```

4. Build the image and put it on a server. The key is the random text
   you put in `FOTA_HMAC_KEY`; you can make one with
   `python3 -c "import secrets; print(secrets.token_hex(32))"`.
   `fota_pack.py --config` reads it from the same file, so the device
   and the image cannot end up with different keys. `fota_server.py` is
   only for the bench:

   ```
   python3 tools/fota_pack.py build/app.bin --config fota_config.h -o latest.fota
   python3 tools/fota_server.py --dir . --port 8080
   ```

   On a real server, upload `latest.fota` to the path in
   `FOTA_UPDATE_URL`. A release then comes down to four steps:
   1. raise `FOTA_FW_VERSION`
   2. build
   3. pack
   4. upload

   The full release routine, including when devices check and how to
   read the result, is in [docs/updating.md](docs/updating.md).

## API

| Function | |
|---|---|
| `fota_init()` | load the boot record; call once at start-up |
| `fota_check(url, &info)` | fetch the header; `FOTA_UPDATE_AVAILABLE`, `FOTA_UP_TO_DATE` or an error |
| `fota_download(url, progress)` | download and verify; resumes a previous partial download |
| `fota_install()` | mark the download ready and reset into the bootloader |
| `fota_update(url, progress)` | check, download and install in one call |
| `fota_confirm()` | the running firmware works, end the trial |
| `fota_is_trial()` | 1 while a new firmware has not confirmed yet |
| `fota_status()` / `fota_clear_status()` | `FOTA_STATUS_UPDATED`, `_ROLLED_BACK`, `_UNCONFIRMED` |
| `fota_running_version()` | `FOTA_FW_VERSION` of the running build |
| `fota_strerror(err)` | text for an error code |
| `fota_boot()` | bootloader entry point |

Every function blocks until it is done. `FOTA_OK` (0) or a positive
value means success; a negative `FOTA_E_*` code means failure.

## Configuration reference

These settings are required:

- `FOTA_HW_ID`, `FOTA_FW_VERSION`
- the layout: `FOTA_BOOT_*`, `FOTA_META_*`, `FOTA_APP_*`, `FOTA_RAM_*`,
  `FOTA_DL_*`
- the settings of the module you picked

Everything else has a default in `fota/fota_defs.h`:

| Setting | Default | |
|---|---|---|
| `FOTA_DL_STORAGE` | `FOTA_STORAGE_INTERNAL` | or `FOTA_STORAGE_W25Q` |
| `FOTA_BAK_SIZE` | 0 | backup slot, 0 = no rollback |
| `FOTA_W25Q_SIZE` | 0 | 0 = read from the JEDEC id |
| `FOTA_HMAC_KEY` | not set | set it; without it unsigned images are accepted |
| `FOTA_MAX_TRIAL_BOOTS` | 3 | boots allowed before rollback |
| `FOTA_BOOT_IWDG` | 0 | start the watchdog before jumping to the application |
| `FOTA_IWDG_TIMEOUT_MS` | 10000 | |
| `FOTA_BOOT_VERIFY_APP` | 0 | CRC check of the application on every boot |
| `FOTA_ALLOW_DOWNGRADE` | 0 | accept any version different from the running one |
| `FOTA_SAVE_STEP` | 16 KB | how often download progress is saved |
| `FOTA_NET_RETRIES` | 5 | reconnects per download |
| `FOTA_HTTP_TIMEOUT_MS` | 30000 | no data for this long = connection lost |
| `FOTA_AT_RX_SIZE` | 2048 | UART receive buffer, power of two |
| `FOTA_UART_CALLBACKS` | 1 | 0 if you define the HAL UART callbacks yourself |
| `FOTA_LOG(...)` | nothing | e.g. `printf(__VA_ARGS__)` |

## Resource use

Measured with GCC 14 for Cortex-M4 at `-Os`. Code is the upper limit
before the linker drops unused functions.

| Build | Code | RAM |
|---|---|---|
| library, SIM7600 + W25Q | 13.7 KB | 4.7 KB (2 KB of it the UART buffer) |
| library, W5500 | 12.8 KB | 3.4 KB |
| bootloader part of the library | 5.7 KB | 0.5 KB |
| whole bootloader, F407 example, with HAL | 12.0 KB | 2.1 KB |
| whole bootloader, F411 example, with HAL | 8.7 KB | 2.0 KB |

The bootloader RAM figures include the 1.5 KB of stack and heap that the
linker script reserves. During a download the calling task needs 2-3 KB
of stack.

## Tests

```
cd tests
make            # builds every variant and runs them
make VERBOSE=1  # with the library log
```

You need a C compiler and Python 3; it runs on Linux and macOS. The
tests cover:

- CRC-32, SHA-256 and HMAC-SHA256 against published test vectors
- the boot record: a power cut at every write, and the newest valid
  record wins
- a full update through each driver (SIM800, SIM7600, Quectel, ESP-AT in
  both reply formats) and over plain sockets, with the download slot both
  in internal flash and on W25Q
- a wrong key, an image for another board, a corrupted image, a missing
  file
- power cuts at twelve points spread over download and install, and
  every few writes of the boot record; each is followed by a fresh boot
  that has to finish the job
- a server that drops the connection every 30 KB
- rollback of a firmware that never confirms
- clean `-Wall -Wextra -Werror` builds of the bootloader
  (`-DFOTA_BOOTLOADER`) and the W5500 driver

## Layout of this repository

```
fota/              the library
  fota_config_template.h
  net/             AT engine and module drivers
  port/            STM32 HAL flash driver and port
bootloader/        main.c for the bootloader project
examples/cubeide/  STM32CubeIDE projects: F407 + SIM7600 + W25Q, F411 + W5500
examples/          configs for F103 + ESP-AT and G474 + Quectel + W25Q
tools/             fota_pack.py, fota_server.py
tests/             automated test suite
docs/              guides, diagrams and the PDF manual (English and Turkish)
```

## License

MIT, see [LICENSE](LICENSE).

Muharrem Arslan
