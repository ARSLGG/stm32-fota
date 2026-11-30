/*
 * stm32-fota - CRC-32, SHA-256, HMAC-SHA256.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 */
#ifndef FOTA_CRYPTO_H
#define FOTA_CRYPTO_H

#include <stdint.h>

/* zlib compatible: start with crc = 0, feed the previous result to continue. */
uint32_t fota_crc32(uint32_t crc, const void *data, uint32_t len);

typedef struct {
    uint32_t h[8];
    uint64_t bytes;
    uint8_t  buf[64];
    uint32_t fill;
} fota_sha256_t;

void fota_sha256_init(fota_sha256_t *c);
void fota_sha256_update(fota_sha256_t *c, const void *data, uint32_t len);
void fota_sha256_final(fota_sha256_t *c, uint8_t out[32]);

void fota_hmac_sha256(const void *key, uint32_t key_len,
                      const void *msg, uint32_t msg_len, uint8_t out[32]);

/* constant time compare, returns 1 when equal */
int  fota_equal_ct(const void *a, const void *b, uint32_t len);

#endif /* FOTA_CRYPTO_H */
