/*
 * stm32-fota - firmware updates over GSM, Wi-Fi or Ethernet for STM32.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 */
#ifndef FOTA_H
#define FOTA_H

#include <stdint.h>
#include <stddef.h>
#include "fota_config.h"
#include "fota_defs.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t version;       /* firmware version of the image on the server */
    uint32_t size;          /* firmware size in bytes, header not included */
    uint32_t build_time;    /* unix time written by fota_pack.py */
} fota_info_t;

/* Called while downloading. done/total are bytes, header included. */
typedef void (*fota_progress_t)(uint32_t done, uint32_t total);

/* ---- application side ---------------------------------------------------- */

int         fota_init(void);

/* Reads only the 128 byte image header from url.
 * Returns FOTA_UPDATE_AVAILABLE, FOTA_UP_TO_DATE or a negative error. */
int         fota_check(const char *url, fota_info_t *info);

/* Downloads the image into the download slot and verifies it. An interrupted
 * download (link loss, reset, power cut) continues where it stopped. */
int         fota_download(const char *url, fota_progress_t progress);

/* Hands the verified image to the bootloader and resets. Returns only on error. */
int         fota_install(void);

/* check + download + install. Returns FOTA_UP_TO_DATE when there is nothing
 * to do, a negative error on failure, and does not return after a successful
 * download. */
int         fota_update(const char *url, fota_progress_t progress);

/* Tell the bootloader the running firmware works. Call it once your
 * application has proved itself (peripherals up, server reachable ...).
 * Until then the image is on trial and gets rolled back after
 * FOTA_MAX_TRIAL_BOOTS resets. */
void        fota_confirm(void);
int         fota_is_trial(void);

/* FOTA_STATUS_* bits left by the bootloader. Cleared by fota_clear_status(). */
uint32_t    fota_status(void);
void        fota_clear_status(void);

uint32_t    fota_running_version(void);
const char *fota_strerror(int err);

/* ---- bootloader side ----------------------------------------------------- */

/* Installs, resumes or rolls back as needed, then starts the application.
 * Never returns. */
void        fota_boot(void);

/* Called when there is no runnable application at all. Weak, override it to
 * blink an LED or open a recovery console. */
void        fota_boot_failed(void);

/* ---- AT modules ---------------------------------------------------------- */

/* Every byte received from the module's UART goes here. The STM32 port does
 * this for you through HAL_UART_RxCpltCallback. */
void        fota_at_rx(uint8_t byte);

#if defined(HAL_UART_MODULE_ENABLED)
/* Only needed with FOTA_UART_CALLBACKS 0: call these from your own
 * HAL_UART_RxCpltCallback / HAL_UART_ErrorCallback. */
void        fota_uart_rx_cplt(UART_HandleTypeDef *huart);
void        fota_uart_error(UART_HandleTypeDef *huart);
#endif

#ifdef __cplusplus
}
#endif

#endif /* FOTA_H */
