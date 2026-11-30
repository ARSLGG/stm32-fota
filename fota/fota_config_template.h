/*
 * stm32-fota configuration
 *
 * Copy this file into your project as fota_config.h. Everything the library
 * needs to know about your board lives here: flash layout, external flash,
 * which network module is fitted, which UART/SPI/GPIO it is wired to, APN,
 * Wi-Fi credentials, the update URL and the signing key.
 *
 * The bootloader and the application must be built with the same layout
 * values. Keep one copy of this file and point both projects at it.
 *
 * Example below: STM32F407VG (1 MB) + SIMCom SIM7600 on USART2 + W25Q32 on
 * SPI1 used as download slot. Change what does not match your board.
 */
#ifndef FOTA_CONFIG_H
#define FOTA_CONFIG_H

/* HAL header of your part: stm32f1xx_hal.h, stm32f4xx_hal.h, stm32g4xx_hal.h ... */
#include "stm32f4xx_hal.h"

/* ------------------------------------------------------------------------- */
/* Identity                                                                  */
/* ------------------------------------------------------------------------- */

/* Board/product id. fota_pack.py writes it into the image header and the
 * device refuses images built for another board. */
#define FOTA_HW_ID              0x00000001u

/* Version of the firmware you are building. fota_pack.py reads it from the
 * binary, so the image header and the running code can never disagree. */
#define FOTA_FW_VERSION         FOTA_VERSION(1, 0, 0)

/* ------------------------------------------------------------------------- */
/* Internal flash layout                                                     */
/* ------------------------------------------------------------------------- */
/*
 * Every region must start and end on an erase unit boundary (page on F0/F1/
 * F3/G0/G4/L0/L4, sector on F2/F4/F7/H7). See docs/memory-layout.md for
 * ready-made layouts.
 *
 * F407VG sectors: 0-3 16 KB, 4 64 KB, 5-11 128 KB
 *   0x08000000  sector 0     bootloader      16 KB
 *   0x08004000  sector 1     boot record A   16 KB
 *   0x08008000  sector 2     boot record B   16 KB
 *   0x0800C000  sector 3     (free, 16 KB)
 *   0x08010000  sectors 4-11 application    960 KB
 */
#define FOTA_BOOT_ADDR          0x08000000u
#define FOTA_BOOT_SIZE          (16u * 1024u)

#define FOTA_META_A_ADDR        0x08004000u
#define FOTA_META_B_ADDR        0x08008000u
#define FOTA_META_SIZE          (16u * 1024u)    /* size of each record area */

#define FOTA_APP_ADDR           0x08010000u
#define FOTA_APP_SIZE           (960u * 1024u)

/* RAM window used to sanity check the application's initial stack pointer.
 * Add the CCM range too if your linker script puts the stack there. */
#define FOTA_RAM_START          0x20000000u
#define FOTA_RAM_END            0x20020000u     /* first address after RAM */
/* #define FOTA_RAM2_START      0x10000000u */
/* #define FOTA_RAM2_END        0x10010000u */

/* ------------------------------------------------------------------------- */
/* Download slot                                                             */
/* ------------------------------------------------------------------------- */
/*
 * Where the new image is downloaded before the bootloader installs it.
 *   FOTA_STORAGE_INTERNAL  part of the MCU flash (address is a CPU address)
 *   FOTA_STORAGE_W25Q      SPI NOR flash: W25Qxx, GD25Qxx, MX25Lxx, IS25LPxx...
 *                          (address is an offset inside the chip)
 * The slot must hold the image header (128 bytes) plus the firmware.
 */
#define FOTA_DL_STORAGE         FOTA_STORAGE_W25Q
#define FOTA_DL_ADDR            0x00000000u
#define FOTA_DL_SIZE            (1024u * 1024u)

/* Optional backup slot. When set, the bootloader keeps a copy of the running
 * firmware and restores it if the new one is never confirmed. 0 = off. */
#define FOTA_BAK_STORAGE        FOTA_STORAGE_W25Q
#define FOTA_BAK_ADDR           0x00100000u
#define FOTA_BAK_SIZE           (1024u * 1024u)

/* ------------------------------------------------------------------------- */
/* External SPI flash (only when a slot uses FOTA_STORAGE_W25Q)              */
/* ------------------------------------------------------------------------- */
/*
 * SPI1 on PA5 SCK / PA6 MISO / PA7 MOSI, chip select on PA4.
 * CubeMX: SPI1 full-duplex master, 8 bit, CPOL low, CPHA 1 edge, MSB first,
 * prescaler for <= 20 MHz to start with. PA4 as GPIO output, initial level
 * high. W25Q /WP and /HOLD tied to 3V3.
 */
#define FOTA_W25Q_SPI           hspi1
#define FOTA_W25Q_CS_PORT       GPIOA
#define FOTA_W25Q_CS_PIN        GPIO_PIN_4
#define FOTA_W25Q_SIZE          0u              /* 0 = read from the JEDEC id */

/* ------------------------------------------------------------------------- */
/* Network module                                                            */
/* ------------------------------------------------------------------------- */
/*
 *   FOTA_NET_SIM800    SIMCom SIM800 / SIM800L / SIM800C / SIM900 (2G)
 *   FOTA_NET_SIM7600   SIMCom SIM7600 / SIM7000 / A7600 / A7670 (LTE)
 *   FOTA_NET_QUECTEL   Quectel EC21 / EC25 / EG91 / EC200U / EC600 / EC800 /
 *                      BG95 / BG96 / BG77 (LTE, LTE-M/NB-IoT)
 *   FOTA_NET_ESPAT     ESP32 / ESP32-C3 / ESP8266 running Espressif ESP-AT
 *   FOTA_NET_W5500     WIZnet W5500 Ethernet on SPI
 *   FOTA_NET_NONE      provide your own transport (see fota/net/fota_net.h)
 */
#define FOTA_NET                FOTA_NET_SIM7600

/* --- AT modules (SIM800, SIM7600, Quectel, ESP-AT) ----------------------- */
/*
 * USART2: PA2 = MCU TX -> module RX, PA3 = MCU RX <- module TX, 115200 8N1.
 * Enable the USART global interrupt in CubeMX (NVIC tab).
 * 1.8 V modules (SIM7600, EC2x, BG9x) need a level shifter on TX/RX.
 */
#define FOTA_AT_UART            huart2

/* The library defines HAL_UART_RxCpltCallback and HAL_UART_ErrorCallback.
 * If your code already has them, set 0 and call fota_uart_rx_cplt(huart) /
 * fota_uart_error(huart) from yours. */
#define FOTA_UART_CALLBACKS     1

/* Cellular modules. PWRKEY/RESET are optional, comment out if not wired.
 * Most breakout boards drive PWRKEY through an NPN transistor, so a high
 * level on the MCU pin pulls the module's PWRKEY low (ACTIVE_LEVEL = 1). */
#define FOTA_MODEM_PWRKEY_PORT  GPIOB
#define FOTA_MODEM_PWRKEY_PIN   GPIO_PIN_0
#define FOTA_MODEM_PWRKEY_ACTIVE_LEVEL 1
/* #define FOTA_MODEM_RESET_PORT   GPIOB */
/* #define FOTA_MODEM_RESET_PIN    GPIO_PIN_1 */
/* #define FOTA_MODEM_RESET_ACTIVE_LEVEL 1 */

#define FOTA_MODEM_APN          "internet"      /* Turkcell, Vodafone TR, Turk Telekom */
#define FOTA_MODEM_APN_USER     ""
#define FOTA_MODEM_APN_PASS     ""
#define FOTA_MODEM_SIM_PIN      ""              /* "" if the SIM has no PIN */

/* ESP-AT. EN and RST are optional (CH_PD and RST on ESP-01). */
/* #define FOTA_WIFI_EN_PORT       GPIOB */
/* #define FOTA_WIFI_EN_PIN        GPIO_PIN_8 */
/* #define FOTA_WIFI_RST_PORT      GPIOB */
/* #define FOTA_WIFI_RST_PIN       GPIO_PIN_9 */
#define FOTA_WIFI_SSID          "my-network"
#define FOTA_WIFI_PASS          "my-password"

/* --- W5500 ----------------------------------------------------------------- */
/*
 * SPI2 on PB13 SCK / PB14 MISO / PB15 MOSI, CS on PB12, RST on PB10.
 * CubeMX: SPI mode 0, up to 20 MHz is safe on most boards.
 */
/* #define FOTA_W5500_SPI          hspi2 */
/* #define FOTA_W5500_CS_PORT      GPIOB */
/* #define FOTA_W5500_CS_PIN       GPIO_PIN_12 */
/* #define FOTA_W5500_RST_PORT     GPIOB */
/* #define FOTA_W5500_RST_PIN      GPIO_PIN_10 */
#define FOTA_W5500_MAC          { 0x02, 0x46, 0x4F, 0x54, 0x41, 0x01 }
#define FOTA_W5500_DHCP         1               /* 0 = use the static values below */
#define FOTA_W5500_IP           { 192, 168, 1, 50 }
#define FOTA_W5500_MASK         { 255, 255, 255, 0 }
#define FOTA_W5500_GW           { 192, 168, 1, 1 }
#define FOTA_W5500_DNS          { 8, 8, 8, 8 }

/* ------------------------------------------------------------------------- */
/* Server and security                                                       */
/* ------------------------------------------------------------------------- */

/* Any static file server that understands HTTP Range requests works
 * (nginx, Apache, S3, tools/fota_server.py). https:// works on ESP-AT and
 * Quectel; the other links use plain HTTP and rely on the HMAC below. */
#define FOTA_UPDATE_URL         "http://fw.example.com/gateway/latest.fota"

/* Shared key for HMAC-SHA256 image authentication. Use the same key with
 * fota_pack.py --key. Remove the line to accept unsigned images. */
#define FOTA_HMAC_KEY           "replace-with-a-long-random-key"

/* ------------------------------------------------------------------------- */
/* Behaviour                                                                 */
/* ------------------------------------------------------------------------- */

/* Boots a new image may run without calling fota_confirm() before the
 * bootloader gives up on it (and restores the backup if there is one). */
#define FOTA_MAX_TRIAL_BOOTS    3u

/* Start the independent watchdog in the bootloader right before jumping.
 * Recommended: a firmware that hangs then counts as a failed boot. Your
 * application must refresh IWDG once this is on. */
#define FOTA_BOOT_IWDG          0
#define FOTA_IWDG_TIMEOUT_MS    10000u

/* Debug output, e.g. #define FOTA_LOG(...) printf(__VA_ARGS__) */
/* #define FOTA_LOG(...) */

#endif /* FOTA_CONFIG_H */
