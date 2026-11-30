/*
 * STM32F103RCT6 (256 KB, 2 KB pages) + ESP-01 / ESP32 running ESP-AT.
 * Download slot in internal flash, no external memory.
 *
 *   0x08000000  boot           16 KB   pages 0-7
 *   0x08004000  record A        2 KB   page 8
 *   0x08004800  record B        2 KB   page 9
 *   0x08005000  application   116 KB
 *   0x08022000  download      120 KB   (header + image up to 116 KB)
 *
 * Wiring: USART2 PA2 (TX) -> ESP RX, PA3 (RX) <- ESP TX, 115200 8N1.
 *         PB8 -> ESP EN (CH_PD), PB9 -> ESP RST. 3.3 V, 500 mA supply
 *         with a 100 uF capacitor close to the module.
 */
#ifndef FOTA_CONFIG_H
#define FOTA_CONFIG_H

#include "stm32f1xx_hal.h"

#define FOTA_HW_ID              0x00000103u
#define FOTA_FW_VERSION         FOTA_VERSION(1, 0, 0)

#define FOTA_BOOT_ADDR          0x08000000u
#define FOTA_BOOT_SIZE          (16u * 1024u)
#define FOTA_META_A_ADDR        0x08004000u
#define FOTA_META_B_ADDR        0x08004800u
#define FOTA_META_SIZE          (2u * 1024u)
#define FOTA_APP_ADDR           0x08005000u
#define FOTA_APP_SIZE           (116u * 1024u)
#define FOTA_RAM_START          0x20000000u
#define FOTA_RAM_END            0x2000C000u     /* 48 KB */

#define FOTA_DL_STORAGE         FOTA_STORAGE_INTERNAL
#define FOTA_DL_ADDR            0x08022000u
#define FOTA_DL_SIZE            (120u * 1024u)

#define FOTA_NET                FOTA_NET_ESPAT
#define FOTA_AT_UART            huart2
#define FOTA_WIFI_EN_PORT       GPIOB
#define FOTA_WIFI_EN_PIN        GPIO_PIN_8
#define FOTA_WIFI_RST_PORT      GPIOB
#define FOTA_WIFI_RST_PIN       GPIO_PIN_9
#define FOTA_WIFI_SSID          "workshop"
#define FOTA_WIFI_PASS          "change-me"

#define FOTA_UPDATE_URL         "https://fw.example.com/f103-demo/latest.fota"
#define FOTA_HMAC_KEY           "replace-with-a-long-random-key"

/* small pages: save progress less often to spare the record areas */
#define FOTA_SAVE_STEP          (32u * 1024u)

#endif
