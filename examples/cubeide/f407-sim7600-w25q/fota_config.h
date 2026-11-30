/*
 * stm32-fota example: STM32F407VG + SIMCom SIM7600 (LTE) + W25Q32 or larger.
 * Shared by f407_boot and f407_app. Change the APN, URL and key for your setup.
 *
 *   internal flash (sectors)
 *   0x08000000  0     bootloader      16 KB
 *   0x08004000  1     boot record A   16 KB
 *   0x08008000  2     boot record B   16 KB
 *   0x0800C000  3     free            16 KB
 *   0x08010000  4-11  application    960 KB
 *
 *   W25Q
 *   0x000000          download         1 MB
 *   0x100000          backup           1 MB
 *
 * Wiring (see docs/wiring.md):
 *   SIM7600   USART2  PA2 (TX) -> module RXD, PA3 (RX) <- module TXD, 115200
 *             PB0 -> PWRKEY through an NPN, 1.8 V level shifter on TX/RX
 *   W25Q      SPI1    PA5 SCK, PA6 MISO, PA7 MOSI, PA4 /CS
 *   log       USART1  PA9 (TX), 115200 8N1
 */
#ifndef FOTA_CONFIG_H
#define FOTA_CONFIG_H

#include "stm32f4xx_hal.h"

#define FOTA_HW_ID              0x00000407u
#define FOTA_FW_VERSION         FOTA_VERSION(1, 0, 0)

#define FOTA_BOOT_ADDR          0x08000000u
#define FOTA_BOOT_SIZE          (16u * 1024u)
#define FOTA_META_A_ADDR        0x08004000u
#define FOTA_META_B_ADDR        0x08008000u
#define FOTA_META_SIZE          (16u * 1024u)
#define FOTA_APP_ADDR           0x08010000u
#define FOTA_APP_SIZE           (960u * 1024u)
#define FOTA_RAM_START          0x20000000u
#define FOTA_RAM_END            0x20020000u

#define FOTA_DL_STORAGE         FOTA_STORAGE_W25Q
#define FOTA_DL_ADDR            0x00000000u
#define FOTA_DL_SIZE            (1024u * 1024u)
#define FOTA_BAK_STORAGE        FOTA_STORAGE_W25Q
#define FOTA_BAK_ADDR           0x00100000u
#define FOTA_BAK_SIZE           (1024u * 1024u)

#define FOTA_W25Q_SPI           hspi1
#define FOTA_W25Q_CS_PORT       GPIOA
#define FOTA_W25Q_CS_PIN        GPIO_PIN_4

#define FOTA_NET                FOTA_NET_SIM7600
#define FOTA_AT_UART            huart2
#define FOTA_MODEM_PWRKEY_PORT  GPIOB
#define FOTA_MODEM_PWRKEY_PIN   GPIO_PIN_0
#define FOTA_MODEM_PWRKEY_ACTIVE_LEVEL 1
#define FOTA_MODEM_APN          "internet"
#define FOTA_MODEM_SIM_PIN      ""

#define FOTA_UPDATE_URL         "http://fw.example.com/f407-demo/latest.fota"
#define FOTA_HMAC_KEY           "stm32-fota-demo-key-change-me"

#define FOTA_MAX_TRIAL_BOOTS    3u

/* log on USART1 in the application, nothing in the bootloader */
#if !defined(FOTA_BOOTLOADER)
#include <stdio.h>
#define FOTA_LOG(...)           printf(__VA_ARGS__)
#endif

#endif /* FOTA_CONFIG_H */
