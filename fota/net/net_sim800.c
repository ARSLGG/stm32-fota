/*
 * stm32-fota - SIMCom SIM800 / SIM800L / SIM800C / SIM900 (GPRS).
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 *
 * Single connection, data read in manual mode (AT+CIPRXGET=1) so nothing
 * arrives unasked and a slow MCU cannot lose bytes.
 */
#include <stdlib.h>
#include <string.h>
#include "fota.h"
#include "fota_port.h"
#include "fota_net.h"
#include "at.h"

#if FOTA_NET == FOTA_NET_SIM800

#define CHUNK   1024u

static volatile int s_closed;

static void on_urc(const char *l)
{
    if (strstr(l, "CLOSED") || strncmp(l, "+PDP: DEACT", 11) == 0)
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

static int sim800_up(void)
{
    char resp[48];

    at_init(on_urc);
    if (modem_power_on(1200, 10000) != AT_OK)
        return FOTA_E_LINK;
    at_cmd(1000, "ATE0");
    at_cmd(1000, "AT+CMEE=2");
    if (modem_sim_ready() != AT_OK)
        return FOTA_E_LINK;
    if (modem_registered(90000) != AT_OK)
        return FOTA_E_LINK;

    at_cmd(10000, "AT+CGATT=1");
    /* answers SHUT OK rather than OK */
    at_sendf("AT+CIPSHUT");
    if (at_wait(NULL, 0, 65000, 1, "SHUT OK") != 0)
        return FOTA_E_LINK;
    at_cmd(1000, "AT+CIPMUX=0");
    at_cmd(1000, "AT+CIPRXGET=1");
    if (at_cmd(5000, "AT+CSTT=\"%s\",\"%s\",\"%s\"",
               FOTA_MODEM_APN, FOTA_MODEM_APN_USER, FOTA_MODEM_APN_PASS) != AT_OK)
        return FOTA_E_LINK;
    if (at_cmd(85000, "AT+CIICR") != AT_OK) {
        FOTA_LOG("sim800: GPRS activation failed, check the APN\r\n");
        return FOTA_E_LINK;
    }
    /* AT+CIFSR prints the IP address and no OK */
    at_sendf("AT+CIFSR");
    if (at_readline(resp, sizeof resp, 5000) < 0 || strchr(resp, '.') == NULL)
        return FOTA_E_LINK;
    FOTA_LOG("sim800: online, IP %s\r\n", resp);
    return FOTA_OK;
}

static int sim800_open(const char *host, uint16_t port, int tls)
{
    int r;

    if (tls)
        return FOTA_E_UNSUPPORTED;      /* SIM800 SSL is too old for most servers */
    s_closed = 0;
    if (at_cmd(5000, "AT+CIPSTART=\"TCP\",\"%s\",\"%u\"", host, (unsigned)port) != AT_OK)
        return FOTA_E_CONNECT;
    r = at_wait(NULL, 0, 75000, 3, "CONNECT OK", "ALREADY CONNECT", "CONNECT FAIL");
    return (r == 0 || r == 1) ? FOTA_OK : FOTA_E_CONNECT;
}

static int sim800_send(const uint8_t *data, uint32_t len)
{
    while (len) {
        uint32_t n = len > CHUNK ? CHUNK : len;
        at_sendf("AT+CIPSEND=%lu", (unsigned long)n);
        if (at_prompt(5000) != AT_OK)
            return FOTA_E_CONNECT;
        at_write(data, n);
        if (at_wait(NULL, 0, 20000, 2, "SEND OK", "SEND FAIL") != 0)
            return FOTA_E_CONNECT;
        data += n;
        len -= n;
    }
    return FOTA_OK;
}

static int sim800_recv(uint8_t *buf, uint32_t max, uint32_t timeout_ms)
{
    uint32_t t0 = fota_port_millis();
    char resp[48];

    for (;;) {
        uint32_t avail;

        /* +CIPRXGET: 4,<bytes waiting> */
        if (at_query(resp, sizeof resp, "+CIPRXGET: 4", 3000, "AT+CIPRXGET=4") != AT_OK)
            return FOTA_E_CLOSED;
        avail = field(resp, 1);

        if (avail) {
            uint32_t want = avail < max ? avail : max, got;
            if (want > CHUNK)
                want = CHUNK;
            /* +CIPRXGET: 2,<got>,<left>\r\n<data>\r\nOK */
            at_sendf("AT+CIPRXGET=2,%lu", (unsigned long)want);
            if (at_wait(resp, sizeof resp, 5000, 1, "+CIPRXGET: 2") != 0)
                return FOTA_E_CLOSED;
            got = field(resp, 1);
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

static void sim800_close(void)
{
    at_cmd(5000, "AT+CIPCLOSE=1");
    s_closed = 1;
}

static void sim800_down(void)
{
    at_sendf("AT+CIPSHUT");
    at_wait(NULL, 0, 65000, 1, "SHUT OK");
}

static const fota_net_t s_net = {
    "sim800", sim800_up, sim800_open, sim800_send, sim800_recv, sim800_close, sim800_down
};

const fota_net_t *fota_net(void)
{
    return &s_net;
}

#endif
