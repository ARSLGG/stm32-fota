/*
 * stm32-fota - image header checks.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 */
#include <string.h>
#include "fota.h"
#include "fota_image.h"
#include "fota_crypto.h"

int fota_img_valid_magic(const fota_hdr_t *h)
{
    return h->magic == FOTA_IMG_MAGIC && h->hdr_size == FOTA_HDR_SIZE;
}

int fota_img_check(const fota_hdr_t *h, uint32_t space)
{
    if (!fota_img_valid_magic(h) || h->hdr_ver != FOTA_IMG_HDR_VER)
        return FOTA_E_IMAGE;
    if (fota_crc32(0, h, FOTA_HDR_CRC_LEN) != h->hdr_crc32)
        return FOTA_E_IMAGE;
    if (h->hw_id != (uint32_t)FOTA_HW_ID)
        return FOTA_E_HWID;
    if (h->load_addr != (uint32_t)FOTA_APP_ADDR)
        return FOTA_E_IMAGE;
    if (h->fw_size == 0u || h->fw_size > (uint32_t)FOTA_APP_SIZE || h->fw_size > space)
        return FOTA_E_SIZE;
    return FOTA_OK;
}

int fota_img_auth(const fota_hdr_t *h)
{
#if defined(FOTA_HMAC_KEY)
    static const char key[] = FOTA_HMAC_KEY;
    uint8_t mac[32];

    if (h->flags & FOTA_IMG_F_HMAC) {
        fota_hmac_sha256(key, sizeof key - 1u, h, FOTA_HDR_SIGNED_LEN, mac);
        return fota_equal_ct(mac, h->hmac, sizeof mac) ? FOTA_OK : FOTA_E_AUTH;
    }
#endif
    return FOTA_REQUIRE_HMAC ? FOTA_E_AUTH : FOTA_OK;
}

int fota_img_verify(const fota_slot_t *s, uint32_t off, const fota_hdr_t *h)
{
    uint8_t buf[128], digest[32];
    fota_sha256_t sha;
    uint32_t crc = 0, done = 0;

    fota_sha256_init(&sha);
    while (done < h->fw_size) {
        uint32_t n = h->fw_size - done;
        if (n > sizeof buf)
            n = sizeof buf;
        if (fota_slot_read(s, off + done, buf, n) != FOTA_OK)
            return FOTA_E_FLASH;
        crc = fota_crc32(crc, buf, n);
        fota_sha256_update(&sha, buf, n);
        done += n;
    }
    fota_sha256_final(&sha, digest);

    if (crc != h->fw_crc32 || !fota_equal_ct(digest, h->sha256, sizeof digest))
        return FOTA_E_IMAGE;
    return fota_img_auth(h);
}
