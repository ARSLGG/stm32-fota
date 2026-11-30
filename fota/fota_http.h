/*
 * stm32-fota - minimal HTTP/1.1 client with Range support.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 */
#ifndef FOTA_HTTP_H
#define FOTA_HTTP_H

#include <stdint.h>

typedef struct {
    char     host[64];
    char     path[192];
    uint16_t port;
    uint8_t  tls;
} fota_url_t;

int fota_url_parse(const char *url, fota_url_t *u);

/* receives the body; return non-zero to abort the transfer */
typedef int (*fota_sink_t)(void *arg, const uint8_t *data, uint32_t len);

/*
 * GET bytes [from, to] of url and pass them to sink in order.
 * Servers that ignore Range (plain 200) are handled by skipping `from`
 * bytes. Follows up to two redirects. Returns the number of bytes delivered
 * or a negative FOTA_E_* code; on error the bytes already delivered are
 * valid, so the caller can resume from there.
 */
int fota_http_get(const char *url, uint32_t from, uint32_t to,
                  fota_sink_t sink, void *arg);

#endif /* FOTA_HTTP_H */
