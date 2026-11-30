/*
 * stm32-fota - Quectel EC21 / EC25 / EG91 / EC200U / EC600 / EC800 /
 *              BG95 / BG96 / BG77.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 *
 * TCP in buffer access mode (QIOPEN ... ,0) and TLS through the QSSL
 * commands. Data is pulled with AT+QIRD / AT+QSSLRECV, which keep working
 * after the server has closed the socket until the buffer is empty.
 */
#include <stdlib.h>
#include <string.h>
#include "fota.h"
#include "fota_port.h"
#include "fota_net.h"
#include "at.h"

#if FOTA_NET == FOTA_NET_QUECTEL

#define CHUNK   1024u

static volatile int s_closed;
static int s_tls;

static void on_urc(const char *l)
{
    if (strncmp(l, "+QIURC: \"closed\"", 16) == 0 ||
        strncmp(l, "+QSSLURC: \"closed\"", 18) == 0 ||
        strncmp(l, "+QIURC: \"pdpdeact\"", 18) == 0)
        s_closed = 1;
}

static uint32_t field(const char *line, int index)
{
    const char *p = strchr(line, ':');

    if (p == NULL)
        return 0;
    p++;
    while (index-- > 0) {
        p = strchr(p, ',');
        if (p == NULL)
            return 0;
        p++;
    }
    return (uint32_t)strtoul(p, NULL, 10);
}

static int quectel_up(void)
{
    char resp[64];

    at_init(on_urc);
    if (modem_power_on(750, 20000) != AT_OK)
        return FOTA_E_LINK;
    at_cmd(1000, "ATE0");
    at_cmd(1000, "AT+CMEE=2");
    if (modem_sim_ready() != AT_OK)
        return FOTA_E_LINK;
    if (modem_registered(120000) != AT_OK)
        return FOTA_E_LINK;

    if (at_cmd(5000, "AT+QICSGP=1,1,\"%s\",\"%s\",\"%s\",%d", FOTA_MODEM_APN,
               FOTA_MODEM_APN_USER, FOTA_MODEM_APN_PASS, FOTA_MODEM_APN_USER[0] ? 1 : 0) != AT_OK)
        return FOTA_E_LINK;

    /* +QIACT: 1,1,1,"10.x.x.x" when the context is already up */
    if (at_query(resp, sizeof resp, "+QIACT: 1,1", 5000, "AT+QIACT?") == AT_OK)
        return FOTA_OK;
    if (at_cmd(150000, "AT+QIACT=1") != AT_OK) {
        FOTA_LOG("quectel: PDP activation failed, check the APN\r\n");
        return FOTA_E_LINK;
    }
    FOTA_LOG("quectel: online\r\n");
    return FOTA_OK;
}

static int quectel_open(const char *host, uint16_t port, int tls)
{
    char resp[48];

    s_tls = tls;
    s_closed = 0;
    if (!tls) {
        at_cmd(10000, "AT+QICLOSE=0");
        if (at_cmd(5000, "AT+QIOPEN=1,0,\"TCP\",\"%s\",%u,0,0", host, (unsigned)port) != AT_OK)
            return FOTA_E_CONNECT;
        /* +QIOPEN: 0,<err> */
        if (at_wait(resp, sizeof resp, 150000, 1, "+QIOPEN: 0") != 0 || field(resp, 1) != 0u)
            return FOTA_E_CONNECT;
        return FOTA_OK;
    }

    /* TLS without server certificate check: the image itself is authenticated */
    at_cmd(1000, "AT+QSSLCFG=\"sslversion\",1,4");
    at_cmd(1000, "AT+QSSLCFG=\"ciphersuite\",1,0xFFFF");
    at_cmd(1000, "AT+QSSLCFG=\"seclevel\",1,0");
    at_cmd(1000, "AT+QSSLCFG=\"sni\",1,1");
    at_cmd(10000, "AT+QSSLCLOSE=0");
    if (at_cmd(5000, "AT+QSSLOPEN=1,1,0,\"%s\",%u,0", host, (unsigned)port) != AT_OK)
        return FOTA_E_CONNECT;
    if (at_wait(resp, sizeof resp, 150000, 1, "+QSSLOPEN: 0") != 0 || field(resp, 1) != 0u)
        return FOTA_E_CONNECT;
    return FOTA_OK;
}

static int quectel_send(const uint8_t *data, uint32_t len)
{
    while (len) {
        uint32_t n = len > CHUNK ? CHUNK : len;
        at_sendf(s_tls ? "AT+QSSLSEND=0,%lu" : "AT+QISEND=0,%lu", (unsigned long)n);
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

static int quectel_recv(uint8_t *buf, uint32_t max, uint32_t timeout_ms)
{
    uint32_t t0 = fota_port_millis();
    const char *prefix = s_tls ? "+QSSLRECV:" : "+QIRD:";
    char resp[48];

    for (;;) {
        uint32_t want = max < CHUNK ? max : CHUNK, got;

        /* +QIRD: <n>\r\n<data>\r\n\r\nOK, n = 0 when the buffer is empty */
        at_sendf(s_tls ? "AT+QSSLRECV=0,%lu" : "AT+QIRD=0,%lu", (unsigned long)want);
        if (at_wait(resp, sizeof resp, 5000, 1, prefix) != 0)
            return FOTA_E_CLOSED;
        got = field(resp, 0);
        if (got > want || at_read(buf, got, 5000) != AT_OK)
            return FOTA_E_CLOSED;
        at_wait(NULL, 0, 2000, 1, "OK");
        if (got)
            return (int)got;
        if (s_closed)
            return FOTA_E_CLOSED;

        if ((uint32_t)(fota_port_millis() - t0) >= timeout_ms)
            return 0;
        fota_port_delay(50);
    }
}

static void quectel_close(void)
{
    at_cmd(10000, s_tls ? "AT+QSSLCLOSE=0" : "AT+QICLOSE=0");
    s_closed = 1;
}

static void quectel_down(void)
{
    at_cmd(40000, "AT+QIDEACT=1");
}

static const fota_net_t s_net = {
    "quectel", quectel_up, quectel_open, quectel_send, quectel_recv, quectel_close, quectel_down
};

const fota_net_t *fota_net(void)
{
    return &s_net;
}

#endif
