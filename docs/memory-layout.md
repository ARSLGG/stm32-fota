# Memory layout

[Türkçe](memory-layout.tr.md)

![Memory map](img/memory.svg)

I split internal flash into four regions. On top of that come the
download slot and an optional backup slot, each either in internal flash
or on a W25Q chip.

```
 FOTA_BOOT_ADDR    bootloader
 FOTA_META_A_ADDR  boot record, area A
 FOTA_META_B_ADDR  boot record, area B
 FOTA_APP_ADDR     application (vector table first)
 FOTA_DL_ADDR      download slot: 128 byte header + new firmware
 FOTA_BAK_ADDR     backup slot: copy of the previous firmware (optional)
```

Rules, all checked by `fota_init()` / `fota_boot()` at run time:

- Every region starts and ends on an erase unit boundary of the memory it
  is in (internal page or sector, 4 KB on W25Q).
- Regions in the same memory do not overlap.
- `FOTA_DL_SIZE >= FOTA_APP_SIZE + 128` if you want to be able to ship an
  image that fills the whole application region. A smaller slot only
  limits the largest image you can send.
- `FOTA_BAK_SIZE >= FOTA_APP_SIZE` for the same reason.
- The two record areas are separate erase units. Each one is written as
  an append-only log of 448 byte records; a full area is erased only
  after the other one holds a newer valid record.

## Erase units by family

| Family | Erase unit |
|---|---|
| F0 | 1 KB or 2 KB pages, `FLASH_PAGE_SIZE` from the HAL |
| F1 | 1 KB pages up to 128 KB parts, 2 KB on 256 KB and larger and on F105/F107 |
| F3 | 2 KB pages |
| F2, F4 | sectors 16, 16, 16, 16, 64, 128, 128 ... KB; 2 MB parts repeat it from 0x08100000 |
| F72x, F73x | as F4 |
| F74x ... F77x | sectors 32, 32, 32, 32, 128, 256 ... KB |
| H7 | `FLASH_SECTOR_SIZE` from the HAL (128 KB on H743/H750/H723, 8 KB on H7A3/H7B0) |
| G0 | 2 KB pages |
| G4 | 2 KB pages (keep the factory dual-bank mode, DBANK = 1, on 512 KB parts) |
| L0 | 128 byte pages |
| L1 | 256 byte pages |
| L4 | 2 KB pages (L4+ parts: 4 KB or 8 KB, from the HAL) |
| WB | 4 KB pages |

Sector-based parts (F2/F4/F7/H7) force large regions: the record areas
cannot be smaller than the sectors they sit in. That is why in the F4
examples I put the bootloader and the two record areas in the three 16 KB
sectors at the start of flash and leave sector 3 unused.

## Ready-made layouts

### STM32F407VG / F417 (1 MB), download on W25Q

| Address | Sector | Use | Size |
|---|---|---|---|
| 0x08000000 | 0 | bootloader | 16 KB |
| 0x08004000 | 1 | record A | 16 KB |
| 0x08008000 | 2 | record B | 16 KB |
| 0x0800C000 | 3 | free | 16 KB |
| 0x08010000 | 4-11 | application | 960 KB |
| W25Q 0x000000 | | download | 1 MB |
| W25Q 0x100000 | | backup | 1 MB |

This is the layout in `fota/fota_config_template.h`.

### STM32F407VG (1 MB), everything internal

| Address | Sector | Use | Size |
|---|---|---|---|
| 0x08000000 | 0 | bootloader | 16 KB |
| 0x08004000 | 1 | record A | 16 KB |
| 0x08008000 | 2 | record B | 16 KB |
| 0x08010000 | 4-7 | application | 448 KB |
| 0x08080000 | 8-11 | download | 512 KB |

No backup slot: a firmware that never confirms keeps running and
`fota_status()` reports `FOTA_STATUS_UNCONFIRMED`.

### STM32F411CE (512 KB)

See `examples/cubeide/f411-w5500/fota_config.h`: 192 KB application, 256 KB
download slot.

### STM32F103RC (256 KB)

See `examples/f103rc-esp-at/fota_config.h`: 16 KB bootloader, 2 KB record
areas, 116 KB application, 120 KB download slot.

### STM32F103C8 (64 KB, many "Blue Pill" chips have 128 KB)

| Address | Use | Size |
|---|---|---|
| 0x08000000 | bootloader | 16 KB |
| 0x08004000 | record A | 1 KB |
| 0x08004400 | record B | 1 KB |
| 0x08004800 | application | 46 KB |
| W25Q 0x000000 | download | 64 KB |

With 64 KB of flash the download slot has to go to a W25Q chip. A 1 KB
record area holds two records, so every second save erases a page. Flash
rated for 10 000 cycles takes that for years of normal use; raise
`FOTA_SAVE_STEP` if you update very often.

### STM32G474RE (512 KB)

See `examples/g474-quectel-w25q/fota_config.h`: 24 KB bootloader, 4 KB
record areas, 480 KB application, download and backup on W25Q64.

## Linker scripts

Bootloader:

```
MEMORY
{
  RAM   (xrw) : ORIGIN = 0x20000000, LENGTH = 128K
  FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 16K     /* FOTA_BOOT_ADDR, FOTA_BOOT_SIZE */
}
```

Application:

```
MEMORY
{
  RAM   (xrw) : ORIGIN = 0x20000000, LENGTH = 128K
  FLASH (rx)  : ORIGIN = 0x08010000, LENGTH = 960K    /* FOTA_APP_ADDR, FOTA_APP_SIZE */
}
```

The numbers have to match `fota_config.h`. `fota_pack.py` refuses a
binary whose reset vector does not point inside the configured
application region, which catches the most common mistake (an
application still linked at 0x08000000).
