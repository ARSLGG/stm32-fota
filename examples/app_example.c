/*
 * stm32-fota - typical use in an application.
 *
 * Bare metal shown; with FreeRTOS put update_task() in its own task with a
 * 2-3 KB stack. All calls block while they work.
 */
#include <stdio.h>
#include "main.h"
#include "fota.h"

#define CHECK_EVERY_MS  (6u * 60u * 60u * 1000u)   /* every 6 hours */

static void on_progress(uint32_t done, uint32_t total)
{
    printf("update: %lu / %lu\r\n", (unsigned long)done, (unsigned long)total);
}

/* your own health check: sensors answer, server reachable, etc. */
static int firmware_looks_healthy(void)
{
    return 1;
}

void app_boot_report(void)
{
    uint32_t v = fota_running_version();

    fota_init();
    printf("firmware %lu.%lu.%lu\r\n", (unsigned long)FOTA_VERSION_MAJOR(v),
           (unsigned long)FOTA_VERSION_MINOR(v), (unsigned long)FOTA_VERSION_PATCH(v));

    if (fota_status() & FOTA_STATUS_ROLLED_BACK)
        printf("last update did not start properly, previous firmware restored\r\n");
    if (fota_status() & FOTA_STATUS_UPDATED)
        printf("running a freshly installed update\r\n");
    fota_clear_status();

    /* A new image stays on trial until it confirms itself. If it hangs or
     * keeps resetting, the bootloader puts the previous one back. */
    if (fota_is_trial() && firmware_looks_healthy())
        fota_confirm();
}

void update_task(void)
{
    static uint32_t last;
    int r;

    if (last != 0u && HAL_GetTick() - last < CHECK_EVERY_MS)
        return;
    last = HAL_GetTick();

    r = fota_update(FOTA_UPDATE_URL, on_progress);  /* resets on success */
    if (r == FOTA_UP_TO_DATE)
        printf("update: nothing new\r\n");
    else
        printf("update: %s\r\n", fota_strerror(r));
}

/* Finer control, e.g. download now and install at night:
 *
 *   fota_info_t info;
 *   if (fota_check(FOTA_UPDATE_URL, &info) == FOTA_UPDATE_AVAILABLE &&
 *       fota_download(FOTA_UPDATE_URL, on_progress) == FOTA_OK) {
 *       ...wait for a quiet moment...
 *       fota_install();
 *   }
 */
