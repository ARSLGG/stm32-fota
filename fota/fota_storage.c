/*
 * stm32-fota - slots, sequential writer and slot copy.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 */
#include <string.h>
#include "fota.h"
#include "fota_storage.h"
#include "fota_crypto.h"

#if FOTA_DL_STORAGE == FOTA_STORAGE_W25Q
#define DL_STORAGE  (&fota_w25q_flash)
#else
#define DL_STORAGE  (&fota_internal_flash)
#endif

#if FOTA_BAK_STORAGE == FOTA_STORAGE_W25Q
#define BAK_STORAGE (&fota_w25q_flash)
#else
#define BAK_STORAGE (&fota_internal_flash)
#endif

#define USES_W25Q   (FOTA_DL_STORAGE == FOTA_STORAGE_W25Q || \
                     (FOTA_BAK_SIZE > 0 && FOTA_BAK_STORAGE == FOTA_STORAGE_W25Q))

static const fota_slot_t s_app = { &fota_internal_flash, FOTA_APP_ADDR, FOTA_APP_SIZE };
static const fota_slot_t s_dl  = { DL_STORAGE, FOTA_DL_ADDR, FOTA_DL_SIZE };
#if FOTA_BAK_SIZE > 0
static const fota_slot_t s_bak = { BAK_STORAGE, FOTA_BAK_ADDR, FOTA_BAK_SIZE };
#endif

const fota_slot_t *fota_slot_app(void) { return &s_app; }
const fota_slot_t *fota_slot_dl(void)  { return &s_dl; }

const fota_slot_t *fota_slot_bak(void)
{
#if FOTA_BAK_SIZE > 0
    return &s_bak;
#else
    return NULL;
#endif
}

/* a slot has to begin and end on erase unit boundaries */
static int slot_aligned(const fota_slot_t *s)
{
    uint32_t start, size;

    if (s->size == 0u)
        return 0;
    size = s->st->unit(s->addr, &start);
    if (size == 0u || start != s->addr)
        return 0;
    size = s->st->unit(s->addr + s->size - 1u, &start);
    return size != 0u && start + size == s->addr + s->size;
}

static int overlaps(const fota_slot_t *a, const fota_slot_t *b)
{
    if (a->st != b->st)
        return 0;
    return a->addr < b->addr + b->size && b->addr < a->addr + a->size;
}

int fota_storage_init(void)
{
    static int ready;

    if (ready)
        return FOTA_OK;
    if (fota_internal_flash.init() != FOTA_OK)
        return FOTA_E_FLASH;
#if USES_W25Q
    if (fota_w25q_flash.init() != FOTA_OK) {
        FOTA_LOG("fota: external flash not found, check SPI and CS wiring\r\n");
        return FOTA_E_FLASH;
    }
#endif
    {
        const fota_slot_t ma = { &fota_internal_flash, FOTA_META_A_ADDR, FOTA_META_SIZE };
        const fota_slot_t mb = { &fota_internal_flash, FOTA_META_B_ADDR, FOTA_META_SIZE };
        if (!slot_aligned(&ma) || !slot_aligned(&mb) || overlaps(&ma, &mb) ||
            overlaps(&ma, &s_app) || overlaps(&mb, &s_app) ||
            overlaps(&ma, &s_dl) || overlaps(&mb, &s_dl)) {
            FOTA_LOG("fota: boot record areas are misplaced (alignment or overlap)\r\n");
            return FOTA_E_PARAM;
        }
    }
    if (!slot_aligned(&s_app) || !slot_aligned(&s_dl) || overlaps(&s_app, &s_dl)) {
        FOTA_LOG("fota: app/download slot layout is wrong (alignment or overlap)\r\n");
        return FOTA_E_PARAM;
    }
#if FOTA_BAK_SIZE > 0
    if (!slot_aligned(&s_bak) || overlaps(&s_bak, &s_app) || overlaps(&s_bak, &s_dl)) {
        FOTA_LOG("fota: backup slot layout is wrong (alignment or overlap)\r\n");
        return FOTA_E_PARAM;
    }
#endif
    ready = 1;
    return FOTA_OK;
}

int fota_slot_read(const fota_slot_t *s, uint32_t off, void *dst, uint32_t len)
{
    if (off > s->size || len > s->size - off)
        return FOTA_E_SIZE;
    return s->st->read(s->addr + off, dst, len) == FOTA_OK ? FOTA_OK : FOTA_E_FLASH;
}

int fota_slot_blank(const fota_slot_t *s, uint32_t off, uint32_t len)
{
    uint8_t b[64];

    while (len) {
        uint32_t i, n = len < sizeof b ? len : (uint32_t)sizeof b;
        if (fota_slot_read(s, off, b, n) != FOTA_OK)
            return 0;
        for (i = 0; i < n; i++)
            if (b[i] != s->st->blank)
                return 0;
        off += n;
        len -= n;
    }
    return 1;
}

int fota_slot_crc(const fota_slot_t *s, uint32_t off, uint32_t len, uint32_t *crc)
{
    uint8_t b[128];
    uint32_t c = 0;

    while (len) {
        uint32_t n = len < sizeof b ? len : (uint32_t)sizeof b;
        if (fota_slot_read(s, off, b, n) != FOTA_OK)
            return FOTA_E_FLASH;
        c = fota_crc32(c, b, n);
        off += n;
        len -= n;
    }
    *crc = c;
    return FOTA_OK;
}

/* ---- sequential writer --------------------------------------------------- */

static int writer_flush(fota_writer_t *w)
{
    const fota_slot_t *s = w->slot;
    uint32_t n = w->fill;

    if (n == 0u)
        return FOTA_OK;
    while (n % s->st->prog)
        w->buf[n++] = s->st->blank;
    if (w->done + n > s->size)
        return FOTA_E_SIZE;

    if (w->check) {
        uint8_t cur[FOTA_WBUF];
        uint32_t i;

        if (s->st->read(s->addr + w->done, cur, n) != FOTA_OK)
            return FOTA_E_FLASH;
        for (i = 0; i < n && cur[i] == s->st->blank; i++)
            ;
        if (i < n) {
            uint32_t start;
            if (memcmp(cur, w->buf, n) == 0) {
                w->done += n;           /* written before the reset, keep it */
                w->fill = 0;
                return FOTA_OK;
            }
            /* this block was cut in half: fetch its whole unit again */
            if (s->st->unit(s->addr + w->done, &start) == 0u)
                return FOTA_E_PARAM;
            w->pos = w->done = w->erased = start - s->addr;
            w->fill = 0;
            w->check = 0;
            return FOTA_REWIND;
        }
        w->check = 0;                   /* reached blank flash, normal writes from here */
    }

    while (w->erased < w->done + n) {
        uint32_t start, size = s->st->unit(s->addr + w->erased, &start);
        if (size == 0u || s->st->erase(start) != FOTA_OK)
            return FOTA_E_FLASH;
        w->erased = start + size - s->addr;
    }
    if (s->st->write(s->addr + w->done, w->buf, n) != FOTA_OK)
        return FOTA_E_FLASH;
    w->done += n;
    w->fill = 0;
    return FOTA_OK;
}

int fota_writer_begin(fota_writer_t *w, const fota_slot_t *s, uint32_t off)
{
    memset(w, 0, sizeof *w);
    w->slot = s;
    off -= off % FOTA_WBUF;
    if (off > s->size)
        return FOTA_E_SIZE;

    if (off != 0u && off != s->size) {
        uint32_t start, size = s->st->unit(s->addr + off, &start);
        uint32_t ustart, uend;

        if (size == 0u)
            return FOTA_E_PARAM;
        ustart = start - s->addr;
        uend = ustart + size;
        if (off == ustart) {
            w->erased = off;            /* erased again on the first write */
        } else {
            w->erased = uend;           /* unit already erased by the earlier run */
            w->check = 1;
        }
    } else {
        w->erased = off;
    }
    w->pos = w->done = off;
    return FOTA_OK;
}

int fota_writer_put(fota_writer_t *w, const void *data, uint32_t len)
{
    const uint8_t *p = data;

    while (len) {
        uint32_t n = FOTA_WBUF - w->fill;
        if (n > len)
            n = len;
        memcpy(w->buf + w->fill, p, n);
        w->fill += n;
        w->pos += n;
        p += n;
        len -= n;
        if (w->fill == FOTA_WBUF) {
            int r = writer_flush(w);
            if (r != FOTA_OK)
                return r;
        }
    }
    return FOTA_OK;
}

int fota_writer_end(fota_writer_t *w)
{
    return writer_flush(w);
}

/* ---- slot to slot copy --------------------------------------------------- */

int fota_slot_copy(const fota_slot_t *dst, const fota_slot_t *src, uint32_t src_off,
                   uint32_t len, uint32_t from, fota_step_t step, void *arg)
{
    uint8_t a[FOTA_WBUF], b[FOTA_WBUF];
    uint32_t off = from;

    if (len > dst->size || src_off > src->size || len > src->size - src_off)
        return FOTA_E_SIZE;

    while (off < len) {
        uint32_t ustart, usize = dst->st->unit(dst->addr + off, &ustart);
        uint32_t p, end;

        if (usize == 0u)
            return FOTA_E_PARAM;
        off = ustart - dst->addr;
        end = off + usize < len ? off + usize : len;
        if (dst->st->erase(ustart) != FOTA_OK)
            return FOTA_E_FLASH;

        for (p = off; p < end; p += FOTA_WBUF) {
            uint32_t n = end - p < FOTA_WBUF ? end - p : FOTA_WBUF;
            uint32_t m = n;
            if (src->st->read(src->addr + src_off + p, a, n) != FOTA_OK)
                return FOTA_E_FLASH;
            while (m % dst->st->prog)
                a[m++] = dst->st->blank;
            if (dst->st->write(dst->addr + p, a, m) != FOTA_OK)
                return FOTA_E_FLASH;
            if (dst->st->read(dst->addr + p, b, n) != FOTA_OK || memcmp(a, b, n) != 0)
                return FOTA_E_FLASH;
        }
        off = end;
        if (step) {
            int r = step(off, arg);
            if (r != FOTA_OK)
                return r;
        }
    }
    return FOTA_OK;
}
