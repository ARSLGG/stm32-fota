/*
 * stm32-fota - image header.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 *
 * A .fota file is this 128 byte header followed by the raw application
 * binary. All fields are little endian. tools/fota_pack.py creates it.
 */
#ifndef FOTA_IMAGE_H
#define FOTA_IMAGE_H

#include <stdint.h>
#include <stddef.h>
#include "fota_storage.h"

#define FOTA_IMG_MAGIC      0x41544F46u     /* "FOTA" */
#define FOTA_IMG_HDR_VER    1u
#define FOTA_IMG_F_HMAC     0x00000001u

typedef struct {
    uint32_t magic;
    uint16_t hdr_size;          /* 128 */
    uint16_t hdr_ver;           /* 1 */
    uint32_t fw_version;        /* FOTA_VERSION(major, minor, patch) */
    uint32_t fw_size;           /* bytes after the header */
    uint32_t load_addr;         /* must equal FOTA_APP_ADDR */
    uint32_t hw_id;             /* must equal FOTA_HW_ID */
    uint32_t flags;             /* FOTA_IMG_F_* */
    uint32_t build_time;        /* unix time */
    uint32_t fw_crc32;          /* CRC-32 of the firmware */
    uint8_t  sha256[32];        /* SHA-256 of the firmware */
    uint8_t  hmac[32];          /* HMAC-SHA256(key, header bytes 0..67) */
    uint8_t  reserved[24];
    uint32_t hdr_crc32;         /* CRC-32 of header bytes 0..123 */
} fota_hdr_t;

typedef char fota_hdr_size_check[(sizeof(fota_hdr_t) == 128u) ? 1 : -1];

#define FOTA_HDR_SIGNED_LEN ((uint32_t)offsetof(fota_hdr_t, hmac))
#define FOTA_HDR_CRC_LEN    ((uint32_t)offsetof(fota_hdr_t, hdr_crc32))

/* Structural checks: magic, header CRC, board id, load address, size. */
int fota_img_check(const fota_hdr_t *h, uint32_t space);

/* HMAC check of the header. Since the header carries the firmware's
 * SHA-256, a valid HMAC authenticates the whole image. */
int fota_img_auth(const fota_hdr_t *h);

/* Full check of the firmware stored at off inside a slot: CRC-32, SHA-256
 * and HMAC. */
int fota_img_verify(const fota_slot_t *s, uint32_t off, const fota_hdr_t *h);

int fota_img_valid_magic(const fota_hdr_t *h);

#endif /* FOTA_IMAGE_H */
