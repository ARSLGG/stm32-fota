/* Host test configuration: an STM32F4-like 1 MB flash, simulated. */
#ifndef FOTA_CONFIG_H
#define FOTA_CONFIG_H

#include <stdio.h>

#define FOTA_HW_ID              0x00000042u
#define FOTA_FW_VERSION         FOTA_VERSION(1, 0, 0)

#define FOTA_BOOT_ADDR          0x08000000u
#define FOTA_BOOT_SIZE          (16u * 1024u)
#define FOTA_META_A_ADDR        0x08004000u
#define FOTA_META_B_ADDR        0x08008000u
#define FOTA_META_SIZE          (16u * 1024u)
#define FOTA_APP_ADDR           0x08020000u     /* sectors 5-7 */
#define FOTA_APP_SIZE           (384u * 1024u)
#define FOTA_RAM_START          0x20000000u
#define FOTA_RAM_END            0x20020000u

#if defined(TEST_EXT)
/* download and backup slots on a simulated 2 MB SPI NOR flash */
#define FOTA_DL_STORAGE         FOTA_STORAGE_W25Q
#define FOTA_DL_ADDR            0x00000000u
#define FOTA_DL_SIZE            (512u * 1024u)
#define FOTA_BAK_STORAGE        FOTA_STORAGE_W25Q
#define FOTA_BAK_ADDR           0x00080000u
#define FOTA_BAK_SIZE           (512u * 1024u)
#else
#define FOTA_DL_STORAGE         FOTA_STORAGE_INTERNAL
#define FOTA_DL_ADDR            0x08080000u     /* sectors 8-11 */
#define FOTA_DL_SIZE            (512u * 1024u)
#endif

#define FOTA_WIFI_SSID          "lab, \"5G\""
#define FOTA_WIFI_PASS          "pass\\word"
#define FOTA_MODEM_APN          "internet"
#define FOTA_W5500_MAC          { 0x02, 0x46, 0x4F, 0x54, 0x41, 0x01 }
#ifndef FOTA_W5500_DHCP
#define FOTA_W5500_DHCP         0
#endif
#define FOTA_W5500_IP           { 192, 168, 1, 50 }
#define FOTA_W5500_MASK         { 255, 255, 255, 0 }
#define FOTA_W5500_GW           { 192, 168, 1, 1 }
#define FOTA_W5500_DNS          { 8, 8, 8, 8 }

#define FOTA_HMAC_KEY           "bench-test-key"
#define FOTA_HTTP_TIMEOUT_MS    4000u
#define FOTA_NET_RETRIES        40u
#define FOTA_SAVE_STEP          (16u * 1024u)
#define FOTA_BOOT_VERIFY_APP    1

#if defined(TEST_VERBOSE)
#define FOTA_LOG(...)           printf(__VA_ARGS__)
#endif

#endif
