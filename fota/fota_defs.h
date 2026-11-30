/*
 * stm32-fota - constants, error codes and defaults.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 *
 * Do not edit. Override any default from fota_config.h.
 */
#ifndef FOTA_DEFS_H
#define FOTA_DEFS_H

#include <stdint.h>

#define FOTA_LIB_VERSION        "1.0.0"

#define FOTA_VERSION(maj, min, patch) \
    (((uint32_t)(maj) << 24) | ((uint32_t)(min) << 16) | (uint32_t)(patch))
#define FOTA_VERSION_MAJOR(v)   ((uint32_t)(v) >> 24)
#define FOTA_VERSION_MINOR(v)   (((uint32_t)(v) >> 16) & 0xFFu)
#define FOTA_VERSION_PATCH(v)   ((uint32_t)(v) & 0xFFFFu)

/* storage */
#define FOTA_STORAGE_INTERNAL   1
#define FOTA_STORAGE_W25Q       2

/* network links */
#define FOTA_NET_NONE           0
#define FOTA_NET_SIM800         1
#define FOTA_NET_SIM7600        2
#define FOTA_NET_QUECTEL        3
#define FOTA_NET_ESPAT          4
#define FOTA_NET_W5500          5

/* results: >= 0 is success */
#define FOTA_OK                 0
#define FOTA_UP_TO_DATE         1
#define FOTA_UPDATE_AVAILABLE   2
#define FOTA_E_PARAM           (-1)
#define FOTA_E_FLASH           (-2)
#define FOTA_E_TIMEOUT         (-3)
#define FOTA_E_LINK            (-4)    /* module did not come online */
#define FOTA_E_CONNECT         (-5)    /* TCP/TLS connect failed */
#define FOTA_E_HTTP            (-6)    /* bad status or malformed response */
#define FOTA_E_IMAGE           (-7)    /* bad header or checksum */
#define FOTA_E_AUTH            (-8)    /* HMAC missing or wrong */
#define FOTA_E_SIZE            (-9)    /* image does not fit */
#define FOTA_E_HWID            (-10)   /* image built for another board */
#define FOTA_E_STATE           (-11)
#define FOTA_E_UNSUPPORTED     (-12)
#define FOTA_E_DNS             (-13)
#define FOTA_E_CLOSED          (-14)   /* peer closed before the body was complete */
#define FOTA_E_MODEM           (-15)   /* module answered ERROR */

/* fota_status() bits, set by the bootloader */
#define FOTA_STATUS_UPDATED     0x01u  /* a new image was installed */
#define FOTA_STATUS_ROLLED_BACK 0x02u  /* the new image failed and the backup was restored */
#define FOTA_STATUS_UNCONFIRMED 0x04u  /* the new image was never confirmed, no backup to restore */

#define FOTA_HDR_SIZE           128u

/* ---- required settings -------------------------------------------------- */
#if !defined(FOTA_HW_ID) || !defined(FOTA_FW_VERSION)
#error "fota_config.h: FOTA_HW_ID and FOTA_FW_VERSION are required"
#endif
#if !defined(FOTA_APP_ADDR) || !defined(FOTA_APP_SIZE)
#error "fota_config.h: FOTA_APP_ADDR and FOTA_APP_SIZE are required"
#endif
#if !defined(FOTA_META_A_ADDR) || !defined(FOTA_META_B_ADDR) || !defined(FOTA_META_SIZE)
#error "fota_config.h: FOTA_META_A_ADDR, FOTA_META_B_ADDR and FOTA_META_SIZE are required"
#endif
#if !defined(FOTA_DL_ADDR) || !defined(FOTA_DL_SIZE)
#error "fota_config.h: FOTA_DL_ADDR and FOTA_DL_SIZE are required"
#endif
#if !defined(FOTA_RAM_START) || !defined(FOTA_RAM_END)
#error "fota_config.h: FOTA_RAM_START and FOTA_RAM_END are required"
#endif

/* ---- defaults ----------------------------------------------------------- */
#ifndef FOTA_DL_STORAGE
#define FOTA_DL_STORAGE         FOTA_STORAGE_INTERNAL
#endif
#ifndef FOTA_BAK_SIZE
#define FOTA_BAK_SIZE           0u
#endif
#ifndef FOTA_BAK_STORAGE
#define FOTA_BAK_STORAGE        FOTA_STORAGE_INTERNAL
#endif
#ifndef FOTA_BAK_ADDR
#define FOTA_BAK_ADDR           0u
#endif
#ifndef FOTA_W25Q_SIZE
#define FOTA_W25Q_SIZE          0u
#endif
/* The bootloader project defines FOTA_BOOTLOADER (compiler -D option) and
 * shares fota_config.h with the application. No network code is built there. */
#if defined(FOTA_BOOTLOADER)
#undef FOTA_NET
#endif
#ifndef FOTA_NET
#define FOTA_NET                FOTA_NET_NONE
#endif
#ifndef FOTA_MAX_TRIAL_BOOTS
#define FOTA_MAX_TRIAL_BOOTS    3u
#endif
#ifndef FOTA_BOOT_IWDG
#define FOTA_BOOT_IWDG          0
#endif
#ifndef FOTA_IWDG_TIMEOUT_MS
#define FOTA_IWDG_TIMEOUT_MS    10000u
#endif
#ifndef FOTA_LSI_HZ
#define FOTA_LSI_HZ             32000u
#endif
/* CRC-check the installed application on every boot. Leave it off while you
 * still flash the application with a debugger: the bootloader cannot tell a
 * fresh debug build from a corrupted image. */
#ifndef FOTA_BOOT_VERIFY_APP
#define FOTA_BOOT_VERIFY_APP    0
#endif
#ifndef FOTA_ALLOW_DOWNGRADE
#define FOTA_ALLOW_DOWNGRADE    0
#endif
/* download/install progress is written to the boot record every N bytes */
#ifndef FOTA_SAVE_STEP
#define FOTA_SAVE_STEP          (16u * 1024u)
#endif
#ifndef FOTA_NET_RETRIES
#define FOTA_NET_RETRIES        5u
#endif
#ifndef FOTA_HTTP_TIMEOUT_MS
#define FOTA_HTTP_TIMEOUT_MS    30000u
#endif
#ifndef FOTA_AT_RX_SIZE
#define FOTA_AT_RX_SIZE         2048u   /* power of two */
#endif
#ifndef FOTA_UART_CALLBACKS
#define FOTA_UART_CALLBACKS     1
#endif
#ifndef FOTA_MODEM_PWRKEY_ACTIVE_LEVEL
#define FOTA_MODEM_PWRKEY_ACTIVE_LEVEL 1
#endif
#ifndef FOTA_MODEM_RESET_ACTIVE_LEVEL
#define FOTA_MODEM_RESET_ACTIVE_LEVEL 1
#endif
#ifndef FOTA_MODEM_APN
#define FOTA_MODEM_APN          "internet"
#endif
#ifndef FOTA_MODEM_APN_USER
#define FOTA_MODEM_APN_USER     ""
#endif
#ifndef FOTA_MODEM_APN_PASS
#define FOTA_MODEM_APN_PASS     ""
#endif
#ifndef FOTA_MODEM_SIM_PIN
#define FOTA_MODEM_SIM_PIN      ""
#endif
#ifndef FOTA_W5500_DHCP
#define FOTA_W5500_DHCP         1
#endif
#if defined(FOTA_HMAC_KEY) && !defined(FOTA_REQUIRE_HMAC)
#define FOTA_REQUIRE_HMAC       1
#endif
#ifndef FOTA_REQUIRE_HMAC
#define FOTA_REQUIRE_HMAC       0
#endif
#ifndef FOTA_LOG
#define FOTA_LOG(...)           ((void)0)
#endif

#if (FOTA_AT_RX_SIZE & (FOTA_AT_RX_SIZE - 1u)) != 0
#error "FOTA_AT_RX_SIZE must be a power of two"
#endif

#endif /* FOTA_DEFS_H */
