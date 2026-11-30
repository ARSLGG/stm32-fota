/*
 * stm32-fota - ESP32 / ESP32-C3 / ESP8266 running Espressif ESP-AT.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 *
 * Single connection in passive receive mode (AT+CIPRECVMODE=1): the module
 * buffers incoming data and the driver pulls it with AT+CIPRECVDATA.
 * Handles both the v1 ("+CIPRECVDATA,<n>:") and v2 ("+CIPRECVDATA:<n>,")
 * reply formats.
 */
#include <stdlib.h>
#include <string.h>
#include "fota.h"
#include "fota_port.h"
#include "fota_net.h"
#include "at.h"

#if FOTA_NET == FOTA_NET_ESPAT

#if !defined(FOTA_WIFI_SSID) || !defined(FOTA_WIFI_PASS)
#error "fota_config.h: FOTA_WIFI_SSID and FOTA_WIFI_PASS are required for ESP-AT"
#endif

#define CHUNK   1460u

static volatile int s_closed;

static void on_urc(const char *l)
{
    if (strcmp(l, "CLOSED") == 0 || strstr(l, ",CLOSED"))
        s_closed = 1;
}

static int espat_up(void)
{
    char ssid[80], pass[136], resp[96];

    at_init(on_urc);
    if (fota_port_has_pin(FOTA_PIN_WIFI_EN))
        fota_port_pin(FOTA_PIN_WIFI_EN, 1);
    if (fota_port_has_pin(FOTA_PIN_WIFI_RST)) {
        fota_port_pin(FOTA_PIN_WIFI_RST, 0);
        fota_port_delay(50);
        fota_port_pin(FOTA_PIN_WIFI_RST, 1);
        at_wait(NULL, 0, 5000, 1, "ready");
    }
    if (modem_sync(5000) != AT_OK) {
        FOTA_LOG("espat: no answer, check baud rate and that ESP-AT is flashed\r\n");
        return FOTA_E_LINK;
    }
    at_cmd(1000, "ATE0");
    at_cmd(2000, "AT+CWMODE=1");

    at_escape(ssid, sizeof ssid, FOTA_WIFI_SSID);
    at_escape(pass, sizeof pass, FOTA_WIFI_PASS);

    /* +CWJAP:"ssid",... when already joined */
    if (!(at_query(resp, sizeof resp, "+CWJAP:", 3000, "AT+CWJAP?") == AT_OK &&
          strstr(resp, FOTA_WIFI_SSID))) {
        if (at_cmd(25000, "AT+CWJAP=\"%s\",\"%s\"", ssid, pass) != AT_OK) {
            FOTA_LOG("espat: cannot join %s\r\n", FOTA_WIFI_SSID);
            return FOTA_E_LINK;
        }
    }
    at_cmd(1000, "AT+CIPMUX=0");
    if (at_cmd(1000, "AT+CIPRECVMODE=1") != AT_OK) {
        FOTA_LOG("espat: firmware too old, passive receive mode is required\r\n");
        return FOTA_E_LINK;
    }
    at_cmd(1000, "AT+CIPDINFO=0");
    FOTA_LOG("espat: joined %s\r\n", FOTA_WIFI_SSID);
    return FOTA_OK;
}

static int espat_open(const char *host, uint16_t port, int tls)
{
    at_cmd(3000, "AT+CIPCLOSE");
    at_flush();
    s_closed = 0;
    if (tls)
        at_cmd(1000, "AT+CIPSSLCCONF=0");   /* no certificate check, ignored by old firmware */
    if (at_cmd(20000, "AT+CIPSTART=\"%s\",\"%s\",%u", tls ? "SSL" : "TCP",
               host, (unsigned)port) != AT_OK)
        return FOTA_E_CONNECT;
    return FOTA_OK;
}

static int espat_send(const uint8_t *data, uint32_t len)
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

static int read_number(uint32_t *v)
{
    int c;

    *v = 0;
    for (;;) {
        c = at_getc(2000);
        if (c < '0' || c > '9')
            return c;
        *v = *v * 10u + (uint32_t)(c - '0');
    }
}

static int espat_recv(uint8_t *buf, uint32_t max, uint32_t timeout_ms)
{
    uint32_t t0 = fota_port_millis();
    char resp[48];

    for (;;) {
        uint32_t avail = 0;

        /* +CIPRECVLEN:<n> */
        if (at_query(resp, sizeof resp, "+CIPRECVLEN:", 3000, "AT+CIPRECVLEN?") == AT_OK)
            avail = (uint32_t)strtoul(resp + 12, NULL, 10);

        if (avail) {
            uint32_t want = avail < max ? avail : max, got;
            int sep;
            if (want > CHUNK)
                want = CHUNK;
            at_sendf("AT+CIPRECVDATA=%lu", (unsigned long)want);
            if (at_expect("+CIPRECVDATA", 5000) != AT_OK)
                return FOTA_E_CLOSED;
            sep = at_getc(2000);                /* ':' (v2) or ',' (v1) */
            if (sep != ':' && sep != ',')
                return FOTA_E_CLOSED;
            sep = read_number(&got);            /* followed by ',' (v2) or ':' (v1) */
            if ((sep != ',' && sep != ':') || got > want || at_read(buf, got, 5000) != AT_OK)
                return FOTA_E_CLOSED;
            at_wait(NULL, 0, 2000, 1, "OK");
            if (got)
                return (int)got;
        } else if (s_closed) {
            return FOTA_E_CLOSED;
        }

        if ((uint32_t)(fota_port_millis() - t0) >= timeout_ms)
            return 0;
        fota_port_delay(20);
    }
}

static void espat_close(void)
{
    at_cmd(3000, "AT+CIPCLOSE");
    s_closed = 1;
}

static void espat_down(void)
{
    /* stay joined; the next update is quicker */
}

static const fota_net_t s_net = {
    "esp-at", espat_up, espat_open, espat_send, espat_recv, espat_close, espat_down
};

const fota_net_t *fota_net(void)
{
    return &s_net;
}

#endif
