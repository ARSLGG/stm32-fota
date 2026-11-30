/*
 * stm32-fota - SIMCom SIM7600 / SIM7000 / A7600 / A7670 (LTE).
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 *
 * TCP/IP application commands (NETOPEN / CIPOPEN) on link 0, manual
 * receive mode so data is pulled with AT+CIPRXGET.
 */
#include <stdlib.h>
#include <string.h>
#include "fota.h"
#include "fota_port.h"
#include "fota_net.h"
#include "at.h"

#if FOTA_NET == FOTA_NET_SIM7600

#define CHUNK   1024u

static volatile int s_closed;

static void on_urc(const char *l)
{
    if (strncmp(l, "+IPCLOSE: 0", 11) == 0 || strncmp(l, "+CIPCLOSE: 0", 12) == 0 ||
        strncmp(l, "+CIPEVENT: NETWORK CLOSED", 25) == 0 || strcmp(l, "CLOSED") == 0)
        s_closed = 1;
}

static uint32_t field(const char *line, int index)
{
    const char *p = line;

    while (index-- > 0) {
        p = strchr(p, ',');
        if (p == NULL)
            return 0;
        p++;
    }
    return (uint32_t)strtoul(p, NULL, 10);
}

static int sim7600_up(void)
{
    char resp[64];
    int r;

    at_init(on_urc);
    if (modem_power_on(600, 20000) != AT_OK)
        return FOTA_E_LINK;
    at_cmd(1000, "ATE0");
    at_cmd(1000, "AT+CMEE=2");
    if (modem_sim_ready() != AT_OK)
        return FOTA_E_LINK;
    if (modem_registered(120000) != AT_OK)
        return FOTA_E_LINK;

    if (at_cmd(5000, "AT+CGDCONT=1,\"IP\",\"%s\"", FOTA_MODEM_APN) != AT_OK)
        return FOTA_E_LINK;
    if (FOTA_MODEM_APN_USER[0])
        at_cmd(5000, "AT+CGAUTH=1,1,\"%s\",\"%s\"", FOTA_MODEM_APN_PASS, FOTA_MODEM_APN_USER);
    at_cmd(1000, "AT+CIPMODE=0");
    at_cmd(1000, "AT+CIPRXGET=1");

    /* already open after a warm restart of the MCU? */
    if (at_query(resp, sizeof resp, "+NETOPEN:", 3000, "AT+NETOPEN?") == AT_OK &&
        strstr(resp, ": 1"))
        return FOTA_OK;

    at_sendf("AT+NETOPEN");
    r = at_wait(resp, sizeof resp, 30000, 2, "+NETOPEN:", "+IP ERROR: Network is already opened");
    if (r == 1 || (r == 0 && strstr(resp, ": 0"))) {
        FOTA_LOG("sim7600: online\r\n");
        return FOTA_OK;
    }
    FOTA_LOG("sim7600: NETOPEN failed, check the APN\r\n");
    return FOTA_E_LINK;
}

static int sim7600_open(const char *host, uint16_t port, int tls)
{
    char resp[48];

    if (tls)
        return FOTA_E_UNSUPPORTED;
    at_cmd(3000, "AT+CIPCLOSE=0");
    at_flush();
    s_closed = 0;
    if (at_cmd(5000, "AT+CIPOPEN=0,\"TCP\",\"%s\",%u", host, (unsigned)port) != AT_OK)
        return FOTA_E_CONNECT;
    /* +CIPOPEN: 0,<err>, 0 = connected */
    if (at_wait(resp, sizeof resp, 60000, 1, "+CIPOPEN: 0") != 0 || field(resp, 1) != 0u)
        return FOTA_E_CONNECT;
    return FOTA_OK;
}

static int sim7600_send(const uint8_t *data, uint32_t len)
{
    while (len) {
        uint32_t n = len > CHUNK ? CHUNK : len;
        at_sendf("AT+CIPSEND=0,%lu", (unsigned long)n);
        if (at_prompt(5000) != AT_OK)
            return FOTA_E_CONNECT;
        at_write(data, n);
        /* OK, then +CIPSEND: 0,<requested>,<sent> */
        if (at_wait(NULL, 0, 20000, 1, "+CIPSEND: 0") != 0)
            return FOTA_E_CONNECT;
        data += n;
        len -= n;
    }
    return FOTA_OK;
}

static int sim7600_recv(uint8_t *buf, uint32_t max, uint32_t timeout_ms)
{
    uint32_t t0 = fota_port_millis();
    char resp[64];

    for (;;) {
        uint32_t avail = 0;

        /* +CIPRXGET: 4,0,<bytes waiting> */
        if (at_query(resp, sizeof resp, "+CIPRXGET: 4", 3000, "AT+CIPRXGET=4,0") == AT_OK)
            avail = field(resp, 2);
        else if (s_closed)
            return FOTA_E_CLOSED;

        if (avail) {
            uint32_t want = avail < max ? avail : max, got;
            if (want > CHUNK)
                want = CHUNK;
            /* +CIPRXGET: 2,0,<got>,<left>\r\n<data>\r\nOK */
            at_sendf("AT+CIPRXGET=2,0,%lu", (unsigned long)want);
            if (at_wait(resp, sizeof resp, 5000, 1, "+CIPRXGET: 2") != 0)
                return FOTA_E_CLOSED;
            got = field(resp, 2);
            if (got > want || at_read(buf, got, 5000) != AT_OK)
                return FOTA_E_CLOSED;
            at_wait(NULL, 0, 2000, 1, "OK");
            if (got)
                return (int)got;
        } else if (s_closed) {
            return FOTA_E_CLOSED;
        }

        if ((uint32_t)(fota_port_millis() - t0) >= timeout_ms)
            return 0;
        fota_port_delay(50);
    }
}

static void sim7600_close(void)
{
    at_cmd(10000, "AT+CIPCLOSE=0");
    s_closed = 1;
}

static void sim7600_down(void)
{
    at_cmd(10000, "AT+NETCLOSE");
}

static const fota_net_t s_net = {
    "sim7600", sim7600_up, sim7600_open, sim7600_send, sim7600_recv, sim7600_close, sim7600_down
};

const fota_net_t *fota_net(void)
{
    return &s_net;
}

#endif
