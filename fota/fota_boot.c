/*
 * stm32-fota - bootloader logic.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 *
 * Every step that changes flash is recorded in the boot record first, so a
 * reset or power cut in the middle of an install or rollback resumes
 * on the next boot. The download slot is never modified here, so an
 * interrupted copy can always be repeated.
 */
#include <string.h>
#include "fota.h"
#include "fota_port.h"
#include "fota_storage.h"
#include "fota_image.h"
#include "fota_meta.h"

static fota_meta_t m;

typedef struct {
    uint32_t total;
    uint32_t saved;
} copy_ctx_t;

static void save(void)
{
    if (fota_meta_save(&m) != FOTA_OK)
        FOTA_LOG("boot: could not write the boot record\r\n");
}

/* progress is stored at unit boundaries, every FOTA_SAVE_STEP bytes */
static int copy_step(uint32_t copied, void *arg)
{
    copy_ctx_t *c = arg;

    if (copied - c->saved >= FOTA_SAVE_STEP && copied < c->total) {
        m.progress = copied;
        c->saved = copied;
        save();
    }
    return FOTA_OK;
}

static int vectors_ok(void)
{
    uint32_t sp, pc;

    if (fota_internal_flash.read(FOTA_APP_ADDR, &sp, 4) != FOTA_OK ||
        fota_internal_flash.read(FOTA_APP_ADDR + 4u, &pc, 4) != FOTA_OK)
        return 0;

    if ((pc & 1u) == 0u || pc <= FOTA_APP_ADDR || pc >= FOTA_APP_ADDR + FOTA_APP_SIZE)
        return 0;
    if ((sp & 3u) == 0u && sp > FOTA_RAM_START && sp <= FOTA_RAM_END)
        return 1;
#if defined(FOTA_RAM2_START) && defined(FOTA_RAM2_END)
    if ((sp & 3u) == 0u && sp > FOTA_RAM2_START && sp <= FOTA_RAM2_END)
        return 1;
#endif
    return 0;
}

static int app_crc_ok(const fota_hdr_t *h)
{
    uint32_t crc;

    if (!fota_img_valid_magic(h))
        return 1;           /* flashed with a programmer, nothing to compare */
    if (fota_slot_crc(fota_slot_app(), 0, h->fw_size, &crc) != FOTA_OK)
        return 0;
    return crc == h->fw_crc32;
}

static int app_ok(void)
{
    if (!vectors_ok())
        return 0;
#if FOTA_BOOT_VERIFY_APP
    if (!app_crc_ok(&m.app))
        return 0;
#endif
    return 1;
}

static int copy_into_app(const fota_slot_t *src, uint32_t src_off, const fota_hdr_t *h)
{
    copy_ctx_t c = { h->fw_size, m.progress };
    int r = fota_slot_copy(fota_slot_app(), src, src_off, h->fw_size, m.progress, copy_step, &c);
    if (r != FOTA_OK)
        return r;
    return app_crc_ok(h) ? FOTA_OK : FOTA_E_IMAGE;
}

static void backup_current(void)
{
    const fota_slot_t *bak = fota_slot_bak();
    copy_ctx_t c;

    if (bak == NULL || !fota_img_valid_magic(&m.app) || m.app.fw_size > bak->size)
        return;
    if ((m.flags & FOTA_MF_BAK_VALID) && memcmp(&m.bak, &m.app, sizeof m.bak) == 0)
        return;             /* already have this one */

    FOTA_LOG("boot: backing up %lu bytes\r\n", (unsigned long)m.app.fw_size);
    m.flags &= ~FOTA_MF_BAK_VALID;
    save();
    c.total = m.app.fw_size;
    c.saved = 0;
    if (fota_slot_copy(bak, fota_slot_app(), 0, m.app.fw_size, 0, NULL, &c) == FOTA_OK) {
        uint32_t crc;
        if (fota_slot_crc(bak, 0, m.app.fw_size, &crc) == FOTA_OK && crc == m.app.fw_crc32) {
            m.bak = m.app;
            m.flags |= FOTA_MF_BAK_VALID;
            save();
        }
    }
}

static void install(void)
{
    const fota_slot_t *dl = fota_slot_dl();
    fota_hdr_t stored;
    int r;

    if (m.state == FOTA_ST_READY) {
        r = fota_img_check(&m.dl, dl->size - FOTA_HDR_SIZE);
        if (r == FOTA_OK && (fota_slot_read(dl, 0, &stored, sizeof stored) != FOTA_OK ||
                             memcmp(&stored, &m.dl, sizeof stored) != 0))
            r = FOTA_E_IMAGE;
        if (r == FOTA_OK)
            r = fota_img_verify(dl, FOTA_HDR_SIZE, &m.dl);
        if (r != FOTA_OK) {
            FOTA_LOG("boot: download slot failed verification (%d), dropped\r\n", r);
            m.state = FOTA_ST_IDLE;
            m.dl_offset = 0;
            m.flags &= ~FOTA_MF_DL_DONE;
            save();
            return;
        }
        backup_current();
        m.state = FOTA_ST_INSTALLING;
        m.progress = 0;
        save();
    }

    FOTA_LOG("boot: installing %lu.%lu.%lu (%lu bytes) from %lu\r\n",
             (unsigned long)FOTA_VERSION_MAJOR(m.dl.fw_version),
             (unsigned long)FOTA_VERSION_MINOR(m.dl.fw_version),
             (unsigned long)FOTA_VERSION_PATCH(m.dl.fw_version),
             (unsigned long)m.dl.fw_size, (unsigned long)m.progress);

    r = copy_into_app(dl, FOTA_HDR_SIZE, &m.dl);
    if (r != FOTA_OK) {
        /* state stays INSTALLING, the next boot tries again from progress */
        FOTA_LOG("boot: install failed (%d)\r\n", r);
        return;
    }

    m.app = m.dl;
    m.state = FOTA_ST_TRIAL;
    m.boot_count = 0;
    m.progress = 0;
    m.dl_offset = 0;
    m.flags &= ~(FOTA_MF_DL_DONE | FOTA_MF_STATUS_MASK);
    m.flags |= FOTA_STATUS_UPDATED;
    save();
}

static int restore(void)
{
    const fota_slot_t *bak = fota_slot_bak();
    int r;

    if (bak == NULL || !(m.flags & FOTA_MF_BAK_VALID))
        return FOTA_E_STATE;

    if (m.state != FOTA_ST_RESTORING) {
        m.state = FOTA_ST_RESTORING;
        m.progress = 0;
        save();
    }
    FOTA_LOG("boot: restoring backup from %lu\r\n", (unsigned long)m.progress);

    r = copy_into_app(bak, 0, &m.bak);
    if (r != FOTA_OK) {
        FOTA_LOG("boot: restore failed (%d)\r\n", r);
        return r;
    }
    m.app = m.bak;
    m.state = FOTA_ST_IDLE;
    m.boot_count = 0;
    m.progress = 0;
    m.flags &= ~FOTA_MF_STATUS_MASK;
    m.flags |= FOTA_STATUS_ROLLED_BACK;
    save();
    return FOTA_OK;
}

static void trial(void)
{
    m.boot_count++;
    if (m.boot_count <= FOTA_MAX_TRIAL_BOOTS) {
        save();
        return;
    }
    FOTA_LOG("boot: new firmware was not confirmed after %lu boots\r\n",
             (unsigned long)FOTA_MAX_TRIAL_BOOTS);
    if (restore() == FOTA_OK)
        return;
    /* nothing to go back to: keep running it, but tell the application */
    m.state = FOTA_ST_IDLE;
    m.boot_count = 0;
    m.flags |= FOTA_STATUS_UNCONFIRMED;
    save();
}

static void start_app(void)
{
    uint32_t sp, pc;

    fota_internal_flash.read(FOTA_APP_ADDR, &sp, 4);
    fota_internal_flash.read(FOTA_APP_ADDR + 4u, &pc, 4);
#if FOTA_BOOT_IWDG
    fota_port_iwdg_start(FOTA_IWDG_TIMEOUT_MS);
#endif
    fota_port_jump(sp, pc);
}

#if defined(__GNUC__)
__attribute__((weak))
#endif
void fota_boot_failed(void)
{
    for (;;)
        fota_port_idle();
}

void fota_boot(void)
{
    int storage = fota_storage_init();

    fota_meta_load(&m);

    if (storage == FOTA_OK) {
        switch (m.state) {
        case FOTA_ST_READY:
        case FOTA_ST_INSTALLING:
            install();
            break;
        case FOTA_ST_RESTORING:
            restore();
            break;
        default:
            break;
        }
        if (m.state == FOTA_ST_TRIAL)
            trial();
    }

    if (app_ok())
        start_app();

    /* The application is not runnable. Try what is left. */
    if (storage == FOTA_OK) {
        FOTA_LOG("boot: no valid application\r\n");
        if (restore() == FOTA_OK && app_ok())
            start_app();
        if (m.flags & FOTA_MF_DL_DONE) {
            m.state = FOTA_ST_READY;
            install();
            if (app_ok())
                start_app();
        }
    }
    fota_boot_failed();
}
