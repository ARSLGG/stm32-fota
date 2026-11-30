/*
 * stm32-fota - application side: check, download, install, confirm.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 */
#include <string.h>
#include "fota.h"
#include "fota_port.h"
#include "fota_storage.h"
#include "fota_image.h"
#include "fota_meta.h"
#include "fota_http.h"
#include "net/fota_net.h"

#if !defined(FOTA_BOOTLOADER)

/*
 * Embedded in the application binary so fota_pack.py can read the version,
 * board id and load address straight from the .bin file.
 */
typedef struct {
    uint32_t magic[2];
    uint32_t version;
    uint32_t hw_id;
    uint32_t load_addr;
    uint32_t reserved;
} fota_app_info_t;

#if defined(__GNUC__)
__attribute__((used))
#endif
const fota_app_info_t fota_app_info = {
    { 0x41544F46u, 0x4F464E49u },           /* "FOTAINFO" */
    FOTA_FW_VERSION, FOTA_HW_ID, FOTA_APP_ADDR, 0
};

static fota_meta_t s_meta;
static int         s_ready;
static fota_hdr_t  s_remote;
static int         s_have_remote;
static int         s_link_up;

typedef struct {
    fota_writer_t   *w;
    fota_progress_t  cb;
    uint32_t         total;
    uint32_t         saved;
    uint32_t         last_cb;
} dl_ctx_t;

typedef struct {
    uint8_t *buf;
    uint32_t len;
    uint32_t got;
} mem_ctx_t;

int fota_init(void)
{
    int r;

    (void)fota_running_version();
    r = fota_storage_init();
    if (r != FOTA_OK)
        return r;
    fota_meta_load(&s_meta);
    s_ready = 1;
    return FOTA_OK;
}

static int ready(void)
{
    return s_ready ? FOTA_OK : fota_init();
}

static int save(void)
{
    return fota_meta_save(&s_meta);
}

static int link_up(void)
{
    const fota_net_t *net = fota_net();
    int r;

    if (net == NULL)
        return FOTA_E_UNSUPPORTED;
    if (s_link_up)
        return FOTA_OK;
    r = net->up();
    if (r == FOTA_OK)
        s_link_up = 1;
    return r;
}

static void link_reset(void)
{
    const fota_net_t *net = fota_net();

    if (net && s_link_up)
        net->down();
    s_link_up = 0;
}

uint32_t fota_running_version(void)
{
    /* A plain read gets folded into a constant and the linker then drops
     * the info block with --gc-sections. fota_pack.py needs it in the .bin. */
    const volatile fota_app_info_t *info = &fota_app_info;
    return info->version;
}

int fota_is_trial(void)
{
    if (ready() != FOTA_OK)
        return 0;
    return s_meta.state == FOTA_ST_TRIAL;
}

void fota_confirm(void)
{
    if (ready() != FOTA_OK || s_meta.state != FOTA_ST_TRIAL)
        return;
    s_meta.state = FOTA_ST_IDLE;
    s_meta.boot_count = 0;
    save();
}

uint32_t fota_status(void)
{
    if (ready() != FOTA_OK)
        return 0;
    return s_meta.flags & FOTA_MF_STATUS_MASK;
}

void fota_clear_status(void)
{
    if (ready() != FOTA_OK || (s_meta.flags & FOTA_MF_STATUS_MASK) == 0u)
        return;
    s_meta.flags &= ~FOTA_MF_STATUS_MASK;
    save();
}

/* ---- check ---------------------------------------------------------------- */

static int mem_sink(void *arg, const uint8_t *data, uint32_t len)
{
    mem_ctx_t *c = arg;
    uint32_t n = c->len - c->got;

    if (n > len)
        n = len;
    memcpy(c->buf + c->got, data, n);
    c->got += n;
    return FOTA_OK;
}

static int fetch_header(const char *url, fota_hdr_t *h)
{
    mem_ctx_t c = { (uint8_t *)h, sizeof *h, 0 };
    int r, tries;

    for (tries = 0; ; tries++) {
        r = link_up();
        if (r == FOTA_OK) {
            c.got = 0;
            r = fota_http_get(url, 0, FOTA_HDR_SIZE - 1u, mem_sink, &c);
            if (r >= 0)
                break;
        }
        if (tries >= 2 || r == FOTA_E_HTTP || r == FOTA_E_UNSUPPORTED || r == FOTA_E_PARAM)
            return r;
        link_reset();
        fota_port_delay(1000);
    }
    if (c.got != FOTA_HDR_SIZE)
        return FOTA_E_HTTP;

    r = fota_img_check(h, fota_slot_dl()->size - FOTA_HDR_SIZE);
    if (r == FOTA_OK)
        r = fota_img_auth(h);
    return r;
}

int fota_check(const char *url, fota_info_t *info)
{
    fota_hdr_t h;
    int r = ready();

    if (r != FOTA_OK)
        return r;
    if (url == NULL)
        return FOTA_E_PARAM;

    r = fetch_header(url, &h);
    if (r != FOTA_OK) {
        FOTA_LOG("fota: header check failed: %s\r\n", fota_strerror(r));
        return r;
    }
    s_remote = h;
    s_have_remote = 1;
    if (info) {
        info->version = h.fw_version;
        info->size = h.fw_size;
        info->build_time = h.build_time;
    }
    if (!FOTA_ALLOW_DOWNGRADE && h.fw_version <= fota_running_version())
        return FOTA_UP_TO_DATE;
    if (FOTA_ALLOW_DOWNGRADE && h.fw_version == fota_running_version())
        return FOTA_UP_TO_DATE;
    return FOTA_UPDATE_AVAILABLE;
}

/* ---- download ------------------------------------------------------------- */

static int dl_sink(void *arg, const uint8_t *data, uint32_t len)
{
    dl_ctx_t *c = arg;
    fota_writer_t *w = c->w;
    int r;

    /* the header bytes must be the ones we checked */
    if (w->pos < FOTA_HDR_SIZE) {
        uint32_t n = FOTA_HDR_SIZE - w->pos;
        if (n > len)
            n = len;
        if (memcmp((const uint8_t *)&s_remote + w->pos, data, n) != 0)
            return FOTA_E_IMAGE;
    }
    if (w->pos + len > c->total)
        len = c->total - w->pos;

    r = fota_writer_put(w, data, len);
    if (r != FOTA_OK)
        return r;

    if (w->done - c->saved >= FOTA_SAVE_STEP) {
        s_meta.dl_offset = w->done;
        c->saved = w->done;
        if (save() != FOTA_OK)
            return FOTA_E_FLASH;
    }
    if (c->cb && (w->pos - c->last_cb >= 4096u || w->pos == c->total)) {
        c->last_cb = w->pos;
        c->cb(w->pos, c->total);
    }
    return FOTA_OK;
}

int fota_download(const char *url, fota_progress_t progress)
{
    const fota_slot_t *dl = fota_slot_dl();
    fota_writer_t w;
    dl_ctx_t c;
    fota_hdr_t stored;
    uint32_t start = 0, total, tries = 0;
    int r = ready();

    if (r != FOTA_OK)
        return r;
    if (!s_have_remote) {
        r = fota_check(url, NULL);
        if (r < 0)
            return r;
    }
    total = FOTA_HDR_SIZE + s_remote.fw_size;
    if (total > dl->size)
        return FOTA_E_SIZE;

    if (s_meta.state == FOTA_ST_DOWNLOADING &&
        memcmp(&s_meta.dl, &s_remote, sizeof s_remote) == 0) {
        if (s_meta.flags & FOTA_MF_DL_DONE)
            return FOTA_OK;                 /* already here and verified */
        start = s_meta.dl_offset;
    }

    r = fota_writer_begin(&w, dl, start);
    if (r != FOTA_OK)
        return r;
    if (w.pos == 0u) {
        s_meta.state = FOTA_ST_DOWNLOADING;
        s_meta.dl = s_remote;
        s_meta.dl_offset = 0;
        s_meta.flags &= ~FOTA_MF_DL_DONE;
        if (save() != FOTA_OK)
            return FOTA_E_FLASH;
    } else {
        FOTA_LOG("fota: resuming download at %lu\r\n", (unsigned long)w.pos);
    }

    c.w = &w;
    c.cb = progress;
    c.total = total;
    c.saved = w.done;
    c.last_cb = 0;

    while (w.pos < total) {
        r = link_up();
        if (r == FOTA_OK)
            r = fota_http_get(url, w.pos, total - 1u, dl_sink, &c);
        if (w.pos >= total)
            break;
        if (r == FOTA_REWIND) {
            FOTA_LOG("fota: partial block found, refetching from %lu\r\n", (unsigned long)w.pos);
            s_meta.dl_offset = w.done;
            c.saved = w.done;
            if (save() != FOTA_OK)
                goto failed;
            continue;
        }
        if (r == FOTA_E_FLASH || r == FOTA_E_SIZE || r == FOTA_E_IMAGE ||
            r == FOTA_E_UNSUPPORTED || r == FOTA_E_PARAM)
            goto failed;
        if (++tries > FOTA_NET_RETRIES) {
            /* keep what we have, the next call continues from here */
            s_meta.dl_offset = w.done;
            save();
            return r < 0 ? r : FOTA_E_TIMEOUT;
        }
        FOTA_LOG("fota: transfer stopped at %lu (%s), retry %lu\r\n",
                 (unsigned long)w.pos, fota_strerror(r), (unsigned long)tries);
        if (r == FOTA_E_LINK || r == FOTA_E_CONNECT)
            link_reset();
        fota_port_delay(2000);
    }

    r = fota_writer_end(&w);
    if (r != FOTA_OK)
        goto failed;

    r = fota_slot_read(dl, 0, &stored, sizeof stored);
    if (r == FOTA_OK && memcmp(&stored, &s_remote, sizeof stored) != 0)
        r = FOTA_E_IMAGE;
    if (r == FOTA_OK)
        r = fota_img_verify(dl, FOTA_HDR_SIZE, &s_remote);
    if (r != FOTA_OK)
        goto failed;

    s_meta.dl_offset = total;
    s_meta.flags |= FOTA_MF_DL_DONE;
    if (save() != FOTA_OK)
        return FOTA_E_FLASH;
    FOTA_LOG("fota: image downloaded and verified\r\n");
    return FOTA_OK;

failed:
    FOTA_LOG("fota: download failed: %s\r\n", fota_strerror(r));
    s_meta.state = FOTA_ST_IDLE;
    s_meta.dl_offset = 0;
    s_meta.flags &= ~FOTA_MF_DL_DONE;
    save();
    return r;
}

/* ---- install ---------------------------------------------------------------- */

int fota_install(void)
{
    const fota_net_t *net = fota_net();
    int r = ready();

    if (r != FOTA_OK)
        return r;
    if (s_meta.state != FOTA_ST_DOWNLOADING || !(s_meta.flags & FOTA_MF_DL_DONE))
        return FOTA_E_STATE;

    s_meta.state = FOTA_ST_READY;
    if (save() != FOTA_OK)
        return FOTA_E_FLASH;
    if (net && s_link_up)
        net->down();
    fota_port_delay(20);
    fota_port_reset();
    return FOTA_E_STATE;
}

int fota_update(const char *url, fota_progress_t progress)
{
    int r = fota_check(url, NULL);

    if (r != FOTA_UPDATE_AVAILABLE)
        return r;
    r = fota_download(url, progress);
    if (r != FOTA_OK)
        return r;
    return fota_install();
}

const char *fota_strerror(int err)
{
    switch (err) {
    case FOTA_OK:               return "ok";
    case FOTA_UP_TO_DATE:       return "up to date";
    case FOTA_UPDATE_AVAILABLE: return "update available";
    case FOTA_E_PARAM:          return "bad parameter or layout";
    case FOTA_E_FLASH:          return "flash error";
    case FOTA_E_TIMEOUT:        return "timeout";
    case FOTA_E_LINK:           return "network link down";
    case FOTA_E_CONNECT:        return "cannot connect to server";
    case FOTA_E_HTTP:           return "bad HTTP response";
    case FOTA_E_IMAGE:          return "image corrupt";
    case FOTA_E_AUTH:           return "image signature invalid";
    case FOTA_E_SIZE:           return "image too large";
    case FOTA_E_HWID:           return "image is for another board";
    case FOTA_E_STATE:          return "wrong state";
    case FOTA_E_UNSUPPORTED:    return "not supported by this link";
    case FOTA_E_DNS:            return "DNS lookup failed";
    case FOTA_E_CLOSED:         return "connection closed early";
    case FOTA_E_MODEM:          return "module error";
    default:                    return "unknown error";
    }
}

#endif /* !FOTA_BOOTLOADER */
