/*
 * stm32-fota - boot record shared by the bootloader and the application.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 *
 * Records are appended to one of two flash areas (A/B). The newest record
 * with a valid CRC wins. When an area is full the other one is erased and
 * used next, so a power cut at any point leaves at least one good record.
 */
#ifndef FOTA_META_H
#define FOTA_META_H

#include <stdint.h>
#include "fota_image.h"

#define FOTA_META_MAGIC     0x4154454Du     /* "META" */

enum {
    FOTA_ST_IDLE = 0,
    FOTA_ST_DOWNLOADING,    /* dl_offset bytes of `dl` are in the download slot */
    FOTA_ST_READY,          /* download verified, install on next boot */
    FOTA_ST_INSTALLING,     /* copying download -> app, `progress` bytes done */
    FOTA_ST_TRIAL,          /* new firmware runs, waiting for fota_confirm() */
    FOTA_ST_RESTORING       /* copying backup -> app, `progress` bytes done */
};

/* flags: low byte mirrors FOTA_STATUS_* for the application */
#define FOTA_MF_STATUS_MASK 0x000000FFu
#define FOTA_MF_DL_DONE     0x00000100u     /* download complete and verified */
#define FOTA_MF_BAK_VALID   0x00000200u     /* `bak` describes the backup slot */

typedef struct {
    uint32_t   magic;
    uint32_t   seq;
    uint32_t   state;
    uint32_t   dl_offset;
    uint32_t   progress;
    uint32_t   boot_count;
    uint32_t   flags;
    uint32_t   reserved0;
    fota_hdr_t dl;          /* image in the download slot */
    fota_hdr_t app;         /* image installed in the app slot (magic 0 = unknown) */
    fota_hdr_t bak;         /* image in the backup slot */
    uint32_t   reserved[7];
    uint32_t   crc;
} fota_meta_t;

typedef char fota_meta_size_check[(sizeof(fota_meta_t) % 32u == 0u) ? 1 : -1];

/* Loads the newest valid record. Returns 1 when one was found, 0 when the
 * areas are empty (out is then set to a clean idle record). */
int fota_meta_load(fota_meta_t *out);
int fota_meta_save(fota_meta_t *m);

#endif /* FOTA_META_H */
