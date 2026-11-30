/*
 * stm32-fota - boot record log.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 */
#include <string.h>
#include "fota.h"
#include "fota_meta.h"
#include "fota_crypto.h"

#define REC         ((uint32_t)sizeof(fota_meta_t))
#define META_CRC_LEN ((uint32_t)offsetof(fota_meta_t, crc))

static const uint32_t area_addr[2] = { FOTA_META_A_ADDR, FOTA_META_B_ADDR };

static uint32_t s_area;     /* area holding the newest record */
static uint32_t s_next;     /* offset of the next record slot in s_area */
static uint32_t s_seq;

static int rec_valid(const fota_meta_t *m)
{
    return m->magic == FOTA_META_MAGIC && fota_crc32(0, m, META_CRC_LEN) == m->crc;
}

static int rec_blank(uint32_t addr)
{
    uint8_t b[32];
    uint32_t off, i;

    for (off = 0; off < REC; off += sizeof b) {
        if (fota_internal_flash.read(addr + off, b, sizeof b) != FOTA_OK)
            return 0;
        for (i = 0; i < sizeof b; i++)
            if (b[i] != fota_internal_flash.blank)
                return 0;
    }
    return 1;
}

static int area_erase(uint32_t base)
{
    uint32_t addr = base;

    while (addr < base + FOTA_META_SIZE) {
        uint32_t start, size = fota_internal_flash.unit(addr, &start);
        if (size == 0u || fota_internal_flash.erase(start) != FOTA_OK)
            return FOTA_E_FLASH;
        addr = start + size;
    }
    return FOTA_OK;
}

static int rec_write(uint32_t addr, const fota_meta_t *m)
{
    fota_meta_t check;

    if (fota_internal_flash.write(addr, m, REC) != FOTA_OK)
        return FOTA_E_FLASH;
    if (fota_internal_flash.read(addr, &check, REC) != FOTA_OK)
        return FOTA_E_FLASH;
    return memcmp(&check, m, REC) == 0 ? FOTA_OK : FOTA_E_FLASH;
}

int fota_meta_load(fota_meta_t *out)
{
    fota_meta_t r;
    uint32_t a, off;
    int found = 0;

    for (a = 0; a < 2u; a++) {
        for (off = 0; off + REC <= FOTA_META_SIZE; off += REC) {
            if (fota_internal_flash.read(area_addr[a] + off, &r, REC) != FOTA_OK)
                continue;
            if (!rec_valid(&r))
                continue;
            if (!found || (int32_t)(r.seq - s_seq) > 0) {
                *out = r;
                s_seq = r.seq;
                s_area = a;
                s_next = off + REC;
                found = 1;
            }
        }
    }

    if (!found) {
        memset(out, 0, sizeof *out);
        out->state = FOTA_ST_IDLE;
        s_seq = 0;
        s_area = 1;                 /* first save goes to area A */
        s_next = FOTA_META_SIZE;
    }
    return found;
}

int fota_meta_save(fota_meta_t *m)
{
    uint32_t other;

    m->magic = FOTA_META_MAGIC;
    m->seq = ++s_seq;
    m->crc = fota_crc32(0, m, META_CRC_LEN);

    while (s_next + REC <= FOTA_META_SIZE) {
        uint32_t addr = area_addr[s_area] + s_next;
        s_next += REC;
        if (rec_blank(addr) && rec_write(addr, m) == FOTA_OK)
            return FOTA_OK;
    }

    /* current area is full: move to the other one */
    other = s_area ^ 1u;
    if (area_erase(area_addr[other]) != FOTA_OK)
        return FOTA_E_FLASH;
    if (rec_write(area_addr[other], m) != FOTA_OK)
        return FOTA_E_FLASH;
    s_area = other;
    s_next = REC;
    return FOTA_OK;
}
