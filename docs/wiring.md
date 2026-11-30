# Wiring

[Türkçe](wiring.tr.md)

The pins below are the ones I use in the examples. Any free pins work, as
long as you set the same ones in CubeMX and in `fota_config.h`.

All AT modules talk at 115200 8N1 out of the box (SIM800 auto-bauds and
locks to the first `AT` it hears). In CubeMX enable the USART global
interrupt; the library receives byte by byte in interrupt mode, no DMA.

## Cellular

### SIMCom SIM800 / SIM800L / SIM800C / SIM900 (2G)

`FOTA_NET_SIM800`

| SIM800L module | STM32 (example) | Note |
|---|---|---|
| VCC | 4.0 V supply | 3.4-4.4 V, peaks of 2 A while transmitting |
| GND | GND | short, thick wire to the supply |
| TXD | PA3 (USART2 RX) | 2.8 V level, an STM32 input reads it fine |
| RXD | PA2 (USART2 TX) | through a divider: 1 k series, 5.6 k to GND (about 2.8 V) |
| RST | PB1, open drain | optional, `FOTA_MODEM_RESET_*`, active level 0 |

Power is where SIM800L boards fail. A 3.3 V LDO or a 5 V pin will make the
module reset during registration. Use a buck converter set to 4.0 V or a
Li-ion cell, with 470-1000 uF low ESR next to the module.

The small red SIM800L board has no PWRKEY pin (it is tied to ground, the
module starts on power-up). On SIM800C/SIM900 shields with a PWRKEY pin,
drive it through an NPN and keep `FOTA_MODEM_PWRKEY_ACTIVE_LEVEL 1`. The
library pulses it for 1.2 s.

2G is switched off or being switched off in many countries. Check your
operator before you pick SIM800 for a new design.

### SIMCom SIM7600 / SIM7000 / A7600 / A7670 (LTE)

`FOTA_NET_SIM7600`

| Module pin | STM32 (example) | Note |
|---|---|---|
| VBAT | 3.8 V supply | 3.4-4.2 V, 2 A peaks |
| TXD | PA3 (USART2 RX) | 1.8 V UART on the bare module |
| RXD | PA2 (USART2 TX) | 1.8 V UART on the bare module |
| PWRKEY | PB0 through NPN | `FOTA_MODEM_PWRKEY_*`, pulsed 600 ms |
| RESET | PB1 through NPN | optional |

The bare SIM7600 and A76xx modules use 1.8 V I/O. Use a level shifter
(TXS0102, or two BSS138 stages) between them and a 3.3 V STM32. Most
"SIM7600 4G HAT" style boards already have one on board; check the
schematic before you leave it out.

### Quectel EC21 / EC25 / EG91 / EC200U / EC600 / EC800 / BG95 / BG96 / BG77

`FOTA_NET_QUECTEL`

| Module pin | STM32 (example) | Note |
|---|---|---|
| VBAT_BB, VBAT_RF | 3.8 V supply | 3.3-4.3 V, 2 A peaks |
| MAIN_TXD | PA10 (USART1 RX) | 1.8 V |
| MAIN_RXD | PA9 (USART1 TX) | 1.8 V |
| PWRKEY | PB0 through NPN | pulsed 750 ms |
| RESET_N | PB1 through NPN | optional |

Same 1.8 V rule as SIMCom. https URLs work on these modules (TLS through
the QSSL commands, no certificate check, see "Security" in the README).

## Wi-Fi

### ESP32 / ESP32-C3 / ESP8266 with Espressif ESP-AT firmware

`FOTA_NET_ESPAT`

| ESP pin | STM32 (example) | Note |
|---|---|---|
| 3V3 | 3.3 V | 500 mA capable, 100 uF next to the module |
| TX (ESP32: GPIO17 on ESP-AT v2, ESP-01: TX) | PA3 (USART2 RX) | 3.3 V, direct |
| RX (ESP32: GPIO16, ESP-01: RX) | PA2 (USART2 TX) | 3.3 V, direct |
| EN / CH_PD | PB8 | optional, held high by the library |
| RST | PB9 | optional, pulsed low 50 ms at start |

ESP-AT on ESP32 moves the AT port off the USB/boot UART: on ESP-AT v2.x
the default AT UART of the ESP32-WROOM is GPIO17 (TX) / GPIO16 (RX), and
the boot log comes out of GPIO1/GPIO3. Check the pin list of the ESP-AT
release you flashed. ESP-01 boards use their only UART.

The library needs `AT+CIPRECVMODE` (passive receive), added in AT
firmware 1.7. Many ESP-01 boards still ship with older AT firmware; flash
a current ESP-AT release first. Both the 1.x and 2.x reply formats of
`AT+CIPRECVDATA` are handled.

## Ethernet

### WIZnet W5500

`FOTA_NET_W5500`

| W5500 module | STM32 (example) | Note |
|---|---|---|
| 3V3 | 3.3 V | about 130 mA |
| SCLK | PB13 (SPI2 SCK) | |
| MISO | PB14 (SPI2 MISO) | |
| MOSI | PB15 (SPI2 MOSI) | |
| SCSn | PB12, GPIO output | `FOTA_W5500_CS_*`, initial level high |
| RSTn | PB10, GPIO output | optional, `FOTA_W5500_RST_*` |
| INTn | not used | |

CubeMX: SPI full-duplex master, 8 bit, CPOL low, CPHA 1 edge (mode 0),
MSB first, up to about 20 MHz with short wires. The driver has its own
DHCP and DNS client, no WIZnet ioLibrary needed. Set `FOTA_W5500_DHCP 0`
for a static address.

## External flash

### W25Qxx and compatible SPI NOR

Any chip that answers JEDEC `9F`, erases 4 KB sectors with `20` and
programs 256 byte pages with `02`: W25Q16/32/64/128/256/512, GD25Q,
MX25L, IS25LP, BY25Q. Chips above 16 MB are driven with the 4-byte
address commands.

| W25Q pin | STM32 (example) | Note |
|---|---|---|
| VCC | 3.3 V | |
| CLK | PA5 (SPI1 SCK) | |
| DO (IO1) | PA6 (SPI1 MISO) | |
| DI (IO0) | PA7 (SPI1 MOSI) | |
| /CS | PA4, GPIO output | `FOTA_W25Q_CS_*`, initial level high |
| /WP (IO2) | 3.3 V | |
| /HOLD (IO3) | 3.3 V | |

CubeMX: SPI mode 0, 8 bit, MSB first. Start below 20 MHz, go up once it
works. W25Q and W5500 can share one SPI bus with separate CS pins: set
`FOTA_W25Q_SPI` and `FOTA_W5500_SPI` to the same handle.

## Before you blame the library

When a module does not answer, these are the things I check first.

- Measure the module supply while it registers to the network. A dip
  below 3.4 V resets most cellular modules.
- Swap TX/RX once. Then look at both lines with a logic analyser.
- Send `AT` from a USB-UART adapter first; if the module does not answer
  there, it will not answer the STM32 either.
- `#define FOTA_LOG(...) printf(__VA_ARGS__)` shows every step of the link
  setup and of the download.
