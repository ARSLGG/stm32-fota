/*
 * stm32-fota - network link interface.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 *
 * One TCP connection at a time is all the updater needs. Each driver in
 * this folder implements these functions on top of its module; the one
 * selected with FOTA_NET is returned by fota_net(). With FOTA_NET_NONE you
 * provide fota_net() yourself, e.g. on top of LwIP sockets.
 */
#ifndef FOTA_NET_H
#define FOTA_NET_H

#include <stdint.h>

typedef struct {
    const char *name;
    /* power on, register/join, get an IP address */
    int  (*up)(void);
    /* tls = 1 for https; return FOTA_E_UNSUPPORTED if the module cannot */
    int  (*open)(const char *host, uint16_t port, int tls);
    int  (*send)(const uint8_t *data, uint32_t len);
    /* > 0 bytes read, 0 nothing within timeout_ms, < 0 closed or error */
    int  (*recv)(uint8_t *buf, uint32_t max, uint32_t timeout_ms);
    void (*close)(void);
    void (*down)(void);
} fota_net_t;

const fota_net_t *fota_net(void);

#endif /* FOTA_NET_H */
