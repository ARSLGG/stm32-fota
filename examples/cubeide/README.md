# STM32CubeIDE examples

[Türkçe](README.tr.md)

Two ready boards, each with two projects: a bootloader and an
application. Both projects use the `fota_config.h` in the same folder and
link the library from the `fota/` folder at the root of the repository.
The HAL drivers are inside the projects, nothing else to download.

| Folder | Board | Link | Download slot | Backup |
|---|---|---|---|---|
| `f407-sim7600-w25q` | STM32F407VG (Discovery or similar) | SIM7600 LTE, USART2 | W25Q, 1 MB | W25Q, 1 MB |
| `f411-w5500` | STM32F411CEU6 "Black Pill" | W5500 Ethernet, SPI2, DHCP | internal flash, 256 KB | none |

Pin connections are at the top of each `fota_config.h` and in
[docs/wiring.md](../../docs/wiring.md). The applications print their log
on USART1 (PA9, 115200 8N1).

## Opening the projects

1. STM32CubeIDE: *File > Import > General > Existing Projects into
   Workspace*.
2. Pick this folder (`examples/cubeide`) as *Select root directory*. Four
   projects show up.
3. **Leave "Copy projects into workspace" unticked.** The projects reach
   the library through a relative link; a copied project cannot find
   `fota/`.
4. *Finish*.

## Building without the IDE

`./build.sh` builds all four projects with `arm-none-eabi-gcc` from the
PATH and packs the applications into `.fota` files. Output goes to
`cli-build/` inside each project.

## First flashing

1. Set your own values in `fota_config.h`:
   - `FOTA_UPDATE_URL`
   - `FOTA_HMAC_KEY` (replace the demo key)
   - `FOTA_MODEM_APN` for SIM7600
2. Build and flash the bootloader project (`f407_boot` or `f411_boot`).
3. Build and flash the application project (`f407_app` or `f411_app`). A
   plain *Run* with the Debug configuration does it. The bootloader starts
   the application at power-up.
4. USART1 shows `f407_app 1.0.0`, followed by the first update check.

## Sending an update

1. Raise `FOTA_FW_VERSION` in `fota_config.h`, for example to
   `FOTA_VERSION(1, 1, 0)`.
2. Build the application project. At the end of the build, `Debug/`
   holds:
   - `f407_app.bin`
   - the signed update `f407_app.fota`

   The step needs `python3` on the computer; on Windows change `python3`
   to `python` in the post-build step. You find it under *Properties >
   C/C++ Build > Settings > Build Steps*.
3. Upload the `.fota` file to `FOTA_UPDATE_URL`. To try it on the bench:

   ```
   python3 tools/fota_server.py --dir examples/cubeide/f411-w5500/f411_app/Debug --port 8080
   ```

4. At its next check (at start-up, then every hour) the board downloads
   the new version, resets and comes up printing `f407_app 1.1.0`.

The whole routine and the error codes are in
[docs/updating.md](../../docs/updating.md).

## Notes

- **Bootloader build.** The bootloader projects define `FOTA_BOOTLOADER`
  and use `-Os` in both configurations (Debug and Release). The size fits
  the 16 KB region with room to spare: about 12 KB on F407, about 9 KB on
  F411.
- **Clock.** The applications run from the internal HSI through the PLL
  (F407 168 MHz, F411 100 MHz), so they start on boards with any crystal.
  Switch to HSE if you need USB.
- **Vector table.** The applications have `USER_VECT_TAB_ADDRESS` enabled
  in `system_stm32f4xx.c` with `VECT_TAB_OFFSET` 0x10000. Their linker
  scripts start `FLASH` at `FOTA_APP_ADDR`.
- **Watchdog.** `f411_app` has the watchdog on (`FOTA_BOOT_IWDG 1`). It
  feeds the IWDG in the main loop, in `fota_port_idle()`,
  `fota_port_delay()` and the progress callback.
- **Regenerating code.** Opening the .ioc and running *Generate Code*
  keeps the user code. Check the `FLASH` line of the linker script and
  the `system_stm32f4xx.c` setting once afterwards.
