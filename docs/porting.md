# Setting up a project

[Türkçe](porting.tr.md)

I keep the bootloader and the application as two separate CubeMX /
STM32CubeIDE projects for the same board. The bootloader is flashed
once; the application is what gets updated. Both include the `fota/` folder and the same `fota_config.h`.

## 1. Pick the layout

Copy `fota/fota_config_template.h` to a folder both projects can reach,
rename it `fota_config.h` and fill in the layout first. Ready-made
layouts are in [memory-layout.md](memory-layout.md).

## 2. Bootloader project

1. New CubeMX project for your MCU. Enable:
   - SYS debug (SWD) as usual
   - the SPI and the CS GPIO of the W25Q chip, only if a slot is on W25Q
   - a UART for log output if you want `FOTA_LOG`
   Nothing else. Clock configuration can stay at the reset default (HSI).
2. Add `fota/` and `fota/port/` sources to the build. In STM32CubeIDE:
   drag the folder into the project, then *Properties > C/C++ General >
   Paths and Symbols*:
   - Includes: the `fota` folder and the folder with `fota_config.h`
   - Symbols: `FOTA_BOOTLOADER`
3. Linker script (`STM32xxxx_FLASH.ld`): set `FLASH` to
   `FOTA_BOOT_ADDR` / `FOTA_BOOT_SIZE`.
4. In `main.c`, call `fota_boot()` after the peripheral init. See
   `bootloader/boot_main.c`.
5. Build with `-Os` and check that the size printed by
   `arm-none-eabi-size` fits in `FOTA_BOOT_SIZE`.
6. Flash it once with the debugger or STM32CubeProgrammer.

With `FOTA_BOOTLOADER` defined the updater, the HTTP client and the
network drivers compile to empty files, so the bootloader can share the
config with an application that uses a modem.

## 3. Application project

1. Your normal CubeMX project, plus the UART or SPI of the network module
   and the control pins listed in [wiring.md](wiring.md). For UART
   modules enable the USART global interrupt.
2. Add `fota/`, `fota/port/` and `fota/net/` to the build, the same include
   paths as the bootloader, no `FOTA_BOOTLOADER` symbol.
3. Linker script: `FLASH` at `FOTA_APP_ADDR` / `FOTA_APP_SIZE`.
4. Vector table offset. The bootloader sets `SCB->VTOR` before it jumps,
   but `SystemInit()` in some HAL versions writes it again. Open
   `Core/Src/system_stm32xxxx.c` and set it to match:

   ```c
   #define USER_VECT_TAB_ADDRESS
   #define VECT_TAB_OFFSET  0x00010000U   /* FOTA_APP_ADDR - 0x08000000 */
   ```

   Older F1/F4 HAL files have no `USER_VECT_TAB_ADDRESS`; just set
   `VECT_TAB_OFFSET`. `FOTA_APP_ADDR` must be aligned to the size of the
   vector table rounded up to a power of two: 0x200 on most parts, 0x400
   on H7, 0x100 on L0. 2 KB pages and all sectors are; on L0 and L1 pick
   an address on a 256 byte boundary.
5. Call `fota_init()` once at start-up, `fota_confirm()` once the new
   firmware has shown it works, and `fota_update()` whenever you want to
   check for an update. See `examples/app_example.c`.
6. Build, then produce the update image:

   ```
   arm-none-eabi-objcopy -O binary app.elf app.bin   # CubeIDE: Properties > C/C++ Build > Settings > MCU Post build outputs > Convert to binary
   python3 tools/fota_pack.py app.bin --config fota_config.h
   ```

   `fota_pack.py` reads the version, board id and load address from the
   `fota_app_info` block that `fota.c` places in the binary.

The first application can be flashed with the debugger like any other
build. The bootloader does not need a header for it; it checks the stack
pointer and reset vector and jumps.

`FOTA_BOOT_VERIFY_APP 1` adds a CRC check of the application on every
boot. The CRC it compares against comes from the last image it installed
over the air, so a build flashed from the IDE after that would fail the
check. Turn it on for production, leave it off while developing.

## UART callbacks

The library defines `HAL_UART_RxCpltCallback` and
`HAL_UART_ErrorCallback`. If your code already has them, set
`FOTA_UART_CALLBACKS 0` and forward the calls:

```c
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    fota_uart_rx_cplt(huart);
    /* your own handling */
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    fota_uart_error(huart);
}
```

## RTOS

All calls are blocking and expect to be called from one task. Give that
task 2-3 KB of stack. Two port functions are weak so they can yield
instead of spinning:

- `fota_port_idle()` runs in every wait loop (default: does nothing)
- `fota_port_delay(ms)` is used for power pulses and retry pauses, up to
  3 s at a time (default: `HAL_Delay`, which busy-waits)

```c
void fota_port_idle(void)
{
    osDelay(1);
}

void fota_port_delay(uint32_t ms)
{
    osDelay(ms);
}
```

## Watchdog

With `FOTA_BOOT_IWDG 1` the bootloader starts the IWDG right before it
jumps, with a timeout of `FOTA_IWDG_TIMEOUT_MS`. Once started it cannot be
stopped, so the application must refresh it, also during a download:
refresh it in `fota_port_idle()`, in `fota_port_delay()` (split long
delays) and in the progress callback. A firmware
that hangs then resets, counts as a failed trial boot and gets rolled
back.

The timeout is computed for a 32 kHz LSI (`FOTA_LSI_HZ`). F1 and some L
parts run LSI at 37-40 kHz; set `FOTA_LSI_HZ` if you need the timeout to
be accurate.

## Cortex-M0 (STM32F0)

Cortex-M0 has no `VTOR`. The application copies its vector table to the
start of SRAM and remaps SRAM to address 0:

1. Application linker script: move RAM up by 192 bytes (48 vectors):

   ```
   RAM (xrw) : ORIGIN = 0x200000C0, LENGTH = 32K - 0xC0
   ```

2. First thing in `main()`, before `HAL_Init()`:

   ```c
   uint32_t *dst = (uint32_t *)0x20000000u;
   const uint32_t *src = (const uint32_t *)FOTA_APP_ADDR;
   for (int i = 0; i < 48; i++)
       dst[i] = src[i];
   __HAL_RCC_SYSCFG_CLK_ENABLE();
   __HAL_SYSCFG_REMAPMEMORY_SRAM();
   ```

G0 and L0 are Cortex-M0+ with `VTOR`; they need none of this.

## Your own transport

`FOTA_NET_NONE` builds no driver and lets you provide one, for example on
top of LwIP sockets on a part with built-in Ethernet:

```c
#include "net/fota_net.h"

static int  my_up(void) { return FOTA_OK; }        /* link already up */
static int  my_open(const char *host, uint16_t port, int tls) { ... }
static int  my_send(const uint8_t *d, uint32_t n) { ... }
static int  my_recv(uint8_t *b, uint32_t max, uint32_t timeout_ms) { ... }
static void my_close(void) { ... }
static void my_down(void) { }

static const fota_net_t my_net = { "lwip", my_up, my_open, my_send, my_recv, my_close, my_down };

const fota_net_t *fota_net(void)
{
    return &my_net;
}
```

`recv` returns the number of bytes read, 0 when nothing arrived within
`timeout_ms`, and a negative value when the peer closed the connection.
`tests/sim.c` has one built this way on POSIX sockets.

## Other families and other toolchains

The internal flash driver (`fota/port/fota_flash_stm32.c`) covers F0, F1,
F2, F3, F4, F7, G0, G4, H7, L0, L1, L4 and WB through the HAL. Another
family needs four functions there: the erase unit of an address, erase
one unit, program one unit of `PROG_SIZE` bytes, and the blank value.

The code is C99 and uses GCC attributes (`weak`, `used`), which GCC,
Clang and Arm Compiler 6 understand. IAR and Keil with Arm Compiler 5 are
not tested.
