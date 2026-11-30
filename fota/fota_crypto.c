/*
 * stm32-fota - CRC-32, SHA-256, HMAC-SHA256.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 *
 * Small and table-light on purpose: this file is linked into the bootloader.
 */
#include <string.h>
#include "fota_crypto.h"

/* ---- CRC-32 (IEEE 802.3, reflected, same as zlib) ------------------------ */

static const uint32_t crc_nibble[16] = {
    0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu,
    0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
    0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
    0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu
};

uint32_t fota_crc32(uint32_t crc, const void *data, uint32_t len)
{
    const uint8_t *p = data;

    crc = ~crc;
    while (len--) {
        crc ^= *p++;
        crc = (crc >> 4) ^ crc_nibble[crc & 0x0Fu];
        crc = (crc >> 4) ^ crc_nibble[crc & 0x0Fu];
    }
    return ~crc;
}

/* ---- SHA-256 (FIPS 180-4) ------------------------------------------------ */

static const uint32_t K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

#define ROR(x, n)   (((x) >> (n)) | ((x) << (32u - (n))))

static void sha256_block(fota_sha256_t *c, const uint8_t *p)
{
    uint32_t w[16], a, b, d, e, f, g, h, cc, t1, t2;
    unsigned i;

    for (i = 0; i < 16u; i++, p += 4)
        w[i] = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];

    a = c->h[0]; b = c->h[1]; cc = c->h[2]; d = c->h[3];
    e = c->h[4]; f = c->h[5]; g = c->h[6]; h = c->h[7];

    for (i = 0; i < 64u; i++) {
        uint32_t wi;
        if (i < 16u) {
            wi = w[i];
        } else {
            uint32_t w15 = w[(i + 1u) & 15u], w2 = w[(i + 14u) & 15u];
            uint32_t s0 = ROR(w15, 7) ^ ROR(w15, 18) ^ (w15 >> 3);
            uint32_t s1 = ROR(w2, 17) ^ ROR(w2, 19) ^ (w2 >> 10);
            wi = w[i & 15u] = w[i & 15u] + s0 + w[(i + 9u) & 15u] + s1;
        }
        t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + wi;
        t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & cc) ^ (b & cc));
        h = g; g = f; f = e; e = d + t1;
        d = cc; cc = b; b = a; a = t1 + t2;
    }

    c->h[0] += a; c->h[1] += b; c->h[2] += cc; c->h[3] += d;
    c->h[4] += e; c->h[5] += f; c->h[6] += g; c->h[7] += h;
}

void fota_sha256_init(fota_sha256_t *c)
{
    static const uint32_t iv[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };
    memcpy(c->h, iv, sizeof iv);
    c->bytes = 0;
    c->fill = 0;
}

void fota_sha256_update(fota_sha256_t *c, const void *data, uint32_t len)
{
    const uint8_t *p = data;

    c->bytes += len;
    while (len) {
        uint32_t n = 64u - c->fill;
        if (n > len)
            n = len;
        memcpy(c->buf + c->fill, p, n);
        c->fill += n;
        p += n;
        len -= n;
        if (c->fill == 64u) {
            sha256_block(c, c->buf);
            c->fill = 0;
        }
    }
}

void fota_sha256_final(fota_sha256_t *c, uint8_t out[32])
{
    uint64_t bits = c->bytes * 8u;
    unsigned i;

    c->buf[c->fill++] = 0x80u;
    if (c->fill > 56u) {
        memset(c->buf + c->fill, 0, 64u - c->fill);
        sha256_block(c, c->buf);
        c->fill = 0;
    }
    memset(c->buf + c->fill, 0, 56u - c->fill);
    for (i = 0; i < 8u; i++)
        c->buf[63u - i] = (uint8_t)(bits >> (8u * i));
    sha256_block(c, c->buf);

    for (i = 0; i < 8u; i++) {
        out[4u * i + 0u] = (uint8_t)(c->h[i] >> 24);
        out[4u * i + 1u] = (uint8_t)(c->h[i] >> 16);
        out[4u * i + 2u] = (uint8_t)(c->h[i] >> 8);
        out[4u * i + 3u] = (uint8_t)(c->h[i]);
    }
}

/* ---- HMAC-SHA256 (RFC 2104) ---------------------------------------------- */

void fota_hmac_sha256(const void *key, uint32_t key_len,
                      const void *msg, uint32_t msg_len, uint8_t out[32])
{
    uint8_t k[64], pad[64], inner[32];
    fota_sha256_t c;
    unsigned i;

    memset(k, 0, sizeof k);
    if (key_len > 64u) {
        fota_sha256_init(&c);
        fota_sha256_update(&c, key, key_len);
        fota_sha256_final(&c, k);
    } else {
        memcpy(k, key, key_len);
    }

    for (i = 0; i < 64u; i++)
        pad[i] = k[i] ^ 0x36u;
    fota_sha256_init(&c);
    fota_sha256_update(&c, pad, 64);
    fota_sha256_update(&c, msg, msg_len);
    fota_sha256_final(&c, inner);

    for (i = 0; i < 64u; i++)
        pad[i] = k[i] ^ 0x5cu;
    fota_sha256_init(&c);
    fota_sha256_update(&c, pad, 64);
    fota_sha256_update(&c, inner, 32);
    fota_sha256_final(&c, out);

    memset(k, 0, sizeof k);
    memset(pad, 0, sizeof pad);
}

int fota_equal_ct(const void *a, const void *b, uint32_t len)
{
    const volatile uint8_t *x = a, *y = b;
    uint8_t diff = 0;

    while (len--)
        diff |= (uint8_t)(*x++ ^ *y++);
    return diff == 0;
}
