/*
 * stm32-fota example: STM32F411CEU6 "Black Pill" (512 KB) + W5500 Ethernet, DHCP.
 * Shared by f411_boot and f411_app.
 *
 *   0x08000000  sector 0     boot          16 KB
 *   0x08004000  sector 1     record A      16 KB
 *   0x08008000  sector 2     record B      16 KB
 *   0x0800C000  sector 3     (free)        16 KB
 *   0x08010000  sectors 4-5  application  192 KB
 *   0x08040000  sectors 6-7  download     256 KB
 *
 * Wiring: SPI2 PB13 SCK, PB14 MISO, PB15 MOSI, PB12 CS, PB10 RST.
 *         W5500 module powered from 3.3 V (it draws ~130 mA).
 *         log: USART1 PA9 (TX), 115200 8N1.
 */
#ifndef FOTA_CONFIG_H
#define FOTA_CONFIG_H

#include "stm32f4xx_hal.h"

#define FOTA_HW_ID              0x00000411u
#define FOTA_FW_VERSION         FOTA_VERSION(1, 0, 0)

#define FOTA_BOOT_ADDR          0x08000000u
#define FOTA_BOOT_SIZE          (16u * 1024u)
#define FOTA_META_A_ADDR        0x08004000u
#define FOTA_META_B_ADDR        0x08008000u
#define FOTA_META_SIZE          (16u * 1024u)
#define FOTA_APP_ADDR           0x08010000u
#define FOTA_APP_SIZE           (192u * 1024u)
#define FOTA_RAM_START          0x20000000u
#define FOTA_RAM_END            0x20020000u     /* 128 KB */

#define FOTA_DL_STORAGE         FOTA_STORAGE_INTERNAL
#define FOTA_DL_ADDR            0x08040000u
#define FOTA_DL_SIZE            (256u * 1024u)

#define FOTA_NET                FOTA_NET_W5500
#define FOTA_W5500_SPI          hspi2
#define FOTA_W5500_CS_PORT      GPIOB
#define FOTA_W5500_CS_PIN       GPIO_PIN_12
#define FOTA_W5500_RST_PORT     GPIOB
#define FOTA_W5500_RST_PIN      GPIO_PIN_10
#define FOTA_W5500_MAC          { 0x02, 0x46, 0x4F, 0x54, 0x41, 0x11 }
#define FOTA_W5500_DHCP         1

#define FOTA_UPDATE_URL         "http://192.168.1.10:8080/f411_app.fota"
#define FOTA_HMAC_KEY           "stm32-fota-demo-key-change-me"

#define FOTA_BOOT_IWDG          1
#define FOTA_IWDG_TIMEOUT_MS    8000u

/* log on USART1 in the application, nothing in the bootloader */
#if !defined(FOTA_BOOTLOADER)
#include <stdio.h>
#define FOTA_LOG(...)           printf(__VA_ARGS__)
#endif

#endif
