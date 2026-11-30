# Updating devices

[Türkçe](updating.tr.md)

This page goes through sending new firmware to a device in the field,
once the library is in the project. Setup is in [porting.md](porting.md);
ready-made projects are in `examples/cubeide/`.

## Once

1. **Make a key.** Generate some random text:

   ```
   python3 -c "import secrets; print(secrets.token_hex(32))"
   ```

   Put it in `fota_config.h` as `FOTA_HMAC_KEY`. That is the only place
   the key lives; `fota_pack.py --config` reads it from the same file.
   Back up `fota_config.h`: without the key you cannot send updates to
   the devices in the field any more.

   If the project repository will be public, move the key into its own
   header (for example `fota_key.h`) and keep that out of git. Then
   `fota_config.h` includes it, and `--config` points at `fota_key.h`.

2. **Set up the server.** Any HTTP server with Range support will do:
   nginx, Apache, the web folder of your hosting, or S3. Put the address
   the device will use in `FOTA_UPDATE_URL`, for example:

   ```
   http://fw.example.com/board-a/latest.fota
   ```

   - Cellular modules reach the server over the internet, so it has to
     be reachable from outside.
   - SIM800, SIM7600 and W5500 use plain `http://`.
   - `https://` only works on ESP-AT and Quectel. That also means places
     that only serve https, such as GitHub Releases, only work with
     those two.

3. **Flash the bootloader.** Build the bootloader project and flash it
   once with an ST-Link. You do not need to touch it again. If you ever
   do, it goes over ST-Link, not over the air.

4. **Flash the first application.** Build the application project and
   flash it with an ST-Link. Every version after this one goes over the
   air.

## Every release

1. **Raise the version** in `fota_config.h`:

   ```c
   #define FOTA_FW_VERSION         FOTA_VERSION(1, 1, 0)
   ```

   A device only downloads an image newer than what it runs. If you
   forget this step, the device reports "up to date" and downloads
   nothing. The bootloader does not use this value, so it does not need
   a rebuild.

2. **Build the application.** In CubeIDE: *Project > Build*. The example
   projects already have the post-build step: after the build, `Debug/`
   holds `app.bin` and the signed `app.fota`. In your own project, add
   it under *Properties > C/C++ Build > Settings > Build Steps >
   Post-build steps*:

   ```
   arm-none-eabi-objcopy -O binary ${ProjName}.elf ${ProjName}.bin && python3 <repo>/tools/fota_pack.py ${ProjName}.bin --config <project>/fota_config.h -o ${ProjName}.fota
   ```

   The step runs in `Debug/`. Replace `<repo>` and `<project>` with your
   own folders; relative paths work. On Windows write `python` instead
   of `python3`. To do it by hand:

   ```
   python3 tools/fota_pack.py Debug/app.bin --config fota_config.h -o latest.fota
   ```

   `fota_pack.py` prints the version, board id and size. Check them
   before you upload.

3. **Upload it.** Copy `app.fota` to the name in `FOTA_UPDATE_URL`
   (`latest.fota`): FTP, `scp`, the file manager of your hosting panel,
   whichever is easiest. Overwriting the old file is all it takes.

   ```
   scp Debug/app.fota user@server:/var/www/fw/board-a/latest.fota
   ```

4. **Devices pick it up.** At the next check, each device:
   1. reads the header and sees the new version
   2. downloads the image and verifies it
   3. resets
   4. the bootloader installs the new firmware
   5. the new firmware starts and calls `fota_confirm()`

   If the connection drops or the power goes, the next attempt carries
   on from where it stopped.

## When a device checks

The application decides that. The check happens wherever you call
`fota_update()`. Three common ways:

Every few hours:

```c
if (HAL_GetTick() - last_check > 6u * 60u * 60u * 1000u) {   /* every 6 hours */
    last_check = HAL_GetTick();
    fota_update(FOTA_UPDATE_URL, NULL);
}
```

Once at start-up:

```c
fota_init();
fota_update(FOTA_UPDATE_URL, NULL);
```

On a command (SMS, MQTT, a Modbus register, a button):

```c
if (update_requested) {
    update_requested = 0;
    fota_update(FOTA_UPDATE_URL, on_progress);
}
```

If the modem is also used for something else (MQTT, SMS), start the
update at a moment when that is closed. The library powers the modem up
and sets up the connection on its own.

## How to tell it worked

- On the first boot of the new firmware, `fota_status()` returns
  `FOTA_STATUS_UPDATED`. If the new firmware did not come up and the old
  one was put back, it returns `FOTA_STATUS_ROLLED_BACK`. Report it to
  your server, a display or a log, then call `fota_clear_status()`.
- `fota_running_version()` gives the running version. Put it in the data
  the device sends, and the server shows which version runs where.
- With `FOTA_LOG` on, every step of the download and the install can be
  read on the UART.

## Try it on the bench first

Before sending anything to the field, update the same board on your
desk:

1. Start the server on your computer:

   ```
   python3 tools/fota_server.py --dir Debug --port 8080
   ```

2. Set the address:
   - Wi-Fi and Ethernet boards on the same network:
     `FOTA_UPDATE_URL "http://<your-computer's-ip>:8080/app.fota"`
   - Cellular boards cannot reach your computer from the internet. Try
     those against the real server.

3. Try the failure cases:
   - For a dropped connection, start the server with `--drop 30000`.
   - For a power cut, pull the plug during the download or the install.

## Error codes

| Code | Meaning | Look at first |
|---|---|---|
| `FOTA_E_LINK` | the module did not get online | supply, antenna, SIM, APN, Wi-Fi password |
| `FOTA_E_CONNECT` | could not connect to the server | address, port, whether the server is reachable from outside |
| `FOTA_E_DNS` | host name did not resolve | spelling of the address, DNS setting (W5500) |
| `FOTA_E_HTTP` | 404 or an unexpected response | file name and path, Range support of the server |
| `FOTA_E_AUTH` | signature did not match | was the image packed with the same `fota_config.h` as the device |
| `FOTA_E_HWID` | image is for another board | was the right project's file uploaded |
| `FOTA_E_SIZE` | image does not fit | `FOTA_APP_SIZE`, `FOTA_DL_SIZE` |
| `FOTA_E_IMAGE` | header or content corrupt | was the file uploaded completely, binary mode in FTP |
| `FOTA_E_CLOSED`, `FOTA_E_TIMEOUT` | download stopped half way | the next call continues from where it stopped |
| `FOTA_UP_TO_DATE` | not an error, the server has nothing newer | was `FOTA_FW_VERSION` raised |
