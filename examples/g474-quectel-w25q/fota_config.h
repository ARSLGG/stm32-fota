/*
 * STM32G474RE (512 KB, dual bank, 2 KB pages) + Quectel EC200U / EC21 +
 * W25Q64 holding the download and backup slots, rollback enabled.
 *
 *   internal flash
 *   0x08000000  boot           24 KB   pages 0-11
 *   0x08006000  record A        4 KB   pages 12-13
 *   0x08007000  record B        4 KB   pages 14-15
 *   0x08008000  application   480 KB
 *
 *   W25Q64 (8 MB)
 *   0x000000    download      512 KB
 *   0x080000    backup        512 KB
 *
 * Wiring: USART1 PA9 (TX) / PA10 (RX) through a 3.3 V <-> 1.8 V level
 *         shifter (EC200U and EC21 use 1.8 V UART), PB0 -> PWRKEY via NPN.
 *         SPI1 PA5 / PA6 / PA7, CS PA4.
 *         Modem supply: 3.8 V / 2 A capable, 470 uF low ESR near the module.
 */
#ifndef FOTA_CONFIG_H
#define FOTA_CONFIG_H

#include "stm32g4xx_hal.h"

#define FOTA_HW_ID              0x00000474u
#define FOTA_FW_VERSION         FOTA_VERSION(1, 0, 0)

#define FOTA_BOOT_ADDR          0x08000000u
#define FOTA_BOOT_SIZE          (24u * 1024u)
#define FOTA_META_A_ADDR        0x08006000u
#define FOTA_META_B_ADDR        0x08007000u
#define FOTA_META_SIZE          (4u * 1024u)
#define FOTA_APP_ADDR           0x08008000u
#define FOTA_APP_SIZE           (480u * 1024u)
#define FOTA_RAM_START          0x20000000u
#define FOTA_RAM_END            0x20020000u

#define FOTA_DL_STORAGE         FOTA_STORAGE_W25Q
#define FOTA_DL_ADDR            0x00000000u
#define FOTA_DL_SIZE            (512u * 1024u)
#define FOTA_BAK_STORAGE        FOTA_STORAGE_W25Q
#define FOTA_BAK_ADDR           0x00080000u
#define FOTA_BAK_SIZE           (512u * 1024u)

#define FOTA_W25Q_SPI           hspi1
#define FOTA_W25Q_CS_PORT       GPIOA
#define FOTA_W25Q_CS_PIN        GPIO_PIN_4

#define FOTA_NET                FOTA_NET_QUECTEL
#define FOTA_AT_UART            huart1
#define FOTA_MODEM_PWRKEY_PORT  GPIOB
#define FOTA_MODEM_PWRKEY_PIN   GPIO_PIN_0
#define FOTA_MODEM_PWRKEY_ACTIVE_LEVEL 1
#define FOTA_MODEM_APN          "internet"

#define FOTA_UPDATE_URL         "https://fw.example.com/g474-gateway/latest.fota"
#define FOTA_HMAC_KEY           "replace-with-a-long-random-key"

#define FOTA_MAX_TRIAL_BOOTS    3u
#define FOTA_BOOT_IWDG          1
#define FOTA_IWDG_TIMEOUT_MS    15000u          /* modem bring-up can be slow */

#endif
