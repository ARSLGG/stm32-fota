/*
 * stm32-fota - storage abstraction and slots.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 */
#ifndef FOTA_STORAGE_H
#define FOTA_STORAGE_H

#include <stdint.h>

typedef struct fota_storage {
    const char *name;
    int       (*init)(void);
    int       (*read)(uint32_t addr, void *dst, uint32_t len);
    /* addr and len are multiples of prog, the target is erased */
    int       (*write)(uint32_t addr, const void *src, uint32_t len);
    /* erases the unit starting at addr */
    int       (*erase)(uint32_t addr);
    /* size of the erase unit holding addr and its start, 0 if out of range */
    uint32_t  (*unit)(uint32_t addr, uint32_t *start);
    uint16_t    prog;       /* program granularity, bytes (<= 32) */
    uint8_t     blank;      /* value of an erased byte */
} fota_storage_t;

typedef struct {
    const fota_storage_t *st;
    uint32_t addr;
    uint32_t size;
} fota_slot_t;

extern const fota_storage_t fota_internal_flash;
extern const fota_storage_t fota_w25q_flash;

int                fota_storage_init(void);
const fota_slot_t *fota_slot_app(void);
const fota_slot_t *fota_slot_dl(void);
const fota_slot_t *fota_slot_bak(void);    /* NULL when FOTA_BAK_SIZE is 0 */

int fota_slot_read(const fota_slot_t *s, uint32_t off, void *dst, uint32_t len);
int fota_slot_blank(const fota_slot_t *s, uint32_t off, uint32_t len);   /* 1 if erased */
int fota_slot_crc(const fota_slot_t *s, uint32_t off, uint32_t len, uint32_t *crc);

/*
 * Sequential writer used for downloads. Erases each unit just before the
 * first write into it and programs in FOTA_WBUF blocks.
 *
 * Resuming: progress is saved every FOTA_SAVE_STEP bytes, so after a reset
 * the flash past the saved offset may already hold data written before the
 * reset. In that case the writer compares instead of programming, block by
 * block, until it reaches blank flash. Only a block that was cut in half
 * forces its erase unit to be downloaded again (FOTA_REWIND).
 */
#define FOTA_WBUF   256u
#define FOTA_REWIND (-100)  /* restart the transfer at w->pos */

typedef struct {
    const fota_slot_t *slot;
    uint32_t pos;           /* bytes accepted (slot offset of the next byte) */
    uint32_t done;          /* bytes programmed */
    uint32_t erased;        /* the unit holding offsets below this is prepared */
    uint32_t fill;
    uint32_t check;         /* compare with flash before programming */
    uint8_t  buf[FOTA_WBUF];
} fota_writer_t;

int fota_writer_begin(fota_writer_t *w, const fota_slot_t *s, uint32_t off);
int fota_writer_put(fota_writer_t *w, const void *data, uint32_t len);
int fota_writer_end(fota_writer_t *w);

/*
 * Copies len bytes from src (starting at src_off) to the start of dst,
 * one dst erase unit at a time, verifying each block after it is written.
 * Starts at `from`, which must be a unit boundary of dst. step() is called
 * after every finished unit with the number of bytes in place so far.
 */
typedef int (*fota_step_t)(uint32_t copied, void *arg);
int fota_slot_copy(const fota_slot_t *dst, const fota_slot_t *src, uint32_t src_off,
                   uint32_t len, uint32_t from, fota_step_t step, void *arg);

#endif /* FOTA_STORAGE_H */
