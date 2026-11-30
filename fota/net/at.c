/*
 * stm32-fota - AT command engine.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 *
 * Received bytes land in a ring buffer from the UART interrupt. Everything
 * else runs in the caller's context: commands are sent, then lines are read
 * until the expected answer shows up. Lines nobody asked for (URCs such as
 * "+QIURC: \"closed\"" or "CLOSED") go to the driver's URC callback.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "fota.h"
#include "fota_port.h"
#include "at.h"

#if FOTA_NET == FOTA_NET_SIM800 || FOTA_NET == FOTA_NET_SIM7600 || \
    FOTA_NET == FOTA_NET_QUECTEL || FOTA_NET == FOTA_NET_ESPAT || defined(FOTA_AT_ALWAYS)

#define MASK (FOTA_AT_RX_SIZE - 1u)

static volatile uint8_t  rb[FOTA_AT_RX_SIZE];
static volatile uint32_t rb_head, rb_tail;
static volatile uint32_t rb_overflow;
static at_urc_t          s_urc;
static char              s_line[AT_LINE_MAX];

void fota_at_rx(uint8_t byte)
{
    uint32_t next = (rb_head + 1u) & MASK;

    if (next == rb_tail) {
        rb_overflow++;
        return;
    }
    rb[rb_head] = byte;
    rb_head = next;
}

void at_init(at_urc_t urc)
{
    s_urc = urc;
    rb_tail = rb_head;
    fota_port_uart_start();
}

void at_flush(void)
{
    rb_tail = rb_head;
}

static int expired(uint32_t t0, uint32_t timeout)
{
    return (uint32_t)(fota_port_millis() - t0) >= timeout;
}

int at_getc(uint32_t timeout)
{
    uint32_t t0 = fota_port_millis();
    uint8_t c;

    while (rb_tail == rb_head) {
        if (expired(t0, timeout))
            return AT_TIMEOUT;
        fota_port_idle();
    }
    c = rb[rb_tail];
    rb_tail = (rb_tail + 1u) & MASK;
    return c;
}

int at_read(uint8_t *dst, uint32_t len, uint32_t timeout)
{
    uint32_t i;

    for (i = 0; i < len; i++) {
        int c = at_getc(timeout);
        if (c < 0)
            return AT_TIMEOUT;
        dst[i] = (uint8_t)c;
    }
    return AT_OK;
}

void at_write(const void *data, uint32_t len)
{
    fota_port_uart_write(data, len);
}

void at_puts(const char *s)
{
    at_write(s, (uint32_t)strlen(s));
}

void at_sendf(const char *fmt, ...)
{
    char cmd[AT_LINE_MAX + 64u];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(cmd, sizeof cmd - 2u, fmt, ap);
    va_end(ap);
    if (n < 0 || (uint32_t)n >= sizeof cmd - 2u)
        return;
    cmd[n++] = '\r';
    at_write(cmd, (uint32_t)n);
}

/* next non-empty line without CR/LF */
int at_readline(char *line, uint32_t max, uint32_t timeout)
{
    uint32_t t0 = fota_port_millis(), n = 0;

    for (;;) {
        uint32_t left = timeout - (fota_port_millis() - t0);
        int c;
        if (expired(t0, timeout))
            return AT_TIMEOUT;
        c = at_getc(left);
        if (c < 0)
            return AT_TIMEOUT;
        if (c == '\r')
            continue;
        if (c == '\n') {
            if (n == 0u)
                continue;
            line[n] = '\0';
            return (int)n;
        }
        if (n + 1u < max)
            line[n++] = (char)c;
    }
}

static int is_error(const char *l)
{
    return strcmp(l, "ERROR") == 0 || strncmp(l, "+CME ERROR", 10) == 0 ||
           strncmp(l, "+CMS ERROR", 10) == 0 || strcmp(l, "SEND FAIL") == 0 ||
           strcmp(l, "FAIL") == 0;
}

static void urc(const char *l)
{
    if (s_urc)
        s_urc(l);
}

static int vexec(char *resp, uint32_t resp_len, const char *prefix,
                 uint32_t timeout, const char *fmt, va_list ap)
{
    char cmd[AT_LINE_MAX + 64u];
    uint32_t t0;
    int n, got = 0;

    n = vsnprintf(cmd, sizeof cmd - 2u, fmt, ap);
    if (n < 0 || (uint32_t)n >= sizeof cmd - 2u)
        return AT_ERROR;
    cmd[n++] = '\r';
    cmd[n] = '\0';
    at_write(cmd, (uint32_t)n);

    t0 = fota_port_millis();
    for (;;) {
        int r;
        if (expired(t0, timeout))
            return AT_TIMEOUT;
        r = at_readline(s_line, sizeof s_line, timeout - (fota_port_millis() - t0));
        if (r < 0)
            return AT_TIMEOUT;
        if (strcmp(s_line, "OK") == 0)
            return (prefix && !got) ? AT_ERROR : AT_OK;
        if (is_error(s_line)) {
            FOTA_LOG("at: %s -> %s\r\n", cmd, s_line);
            return AT_ERROR;
        }
        if (prefix && !got && strncmp(s_line, prefix, strlen(prefix)) == 0) {
            if (resp) {
                strncpy(resp, s_line, resp_len - 1u);
                resp[resp_len - 1u] = '\0';
            }
            got = 1;
            continue;
        }
        urc(s_line);
    }
}

int at_cmd(uint32_t timeout, const char *fmt, ...)
{
    va_list ap;
    int r;

    va_start(ap, fmt);
    r = vexec(NULL, 0, NULL, timeout, fmt, ap);
    va_end(ap);
    return r;
}

int at_query(char *resp, uint32_t resp_len, const char *prefix,
             uint32_t timeout, const char *fmt, ...)
{
    va_list ap;
    int r;

    va_start(ap, fmt);
    r = vexec(resp, resp_len, prefix, timeout, fmt, ap);
    va_end(ap);
    return r;
}

int at_wait(char *line, uint32_t line_len, uint32_t timeout, int n, ...)
{
    uint32_t t0 = fota_port_millis();

    for (;;) {
        va_list ap;
        int i, r;

        if (expired(t0, timeout))
            return AT_TIMEOUT;
        r = at_readline(s_line, sizeof s_line, timeout - (fota_port_millis() - t0));
        if (r < 0)
            return AT_TIMEOUT;

        va_start(ap, n);
        for (i = 0; i < n; i++) {
            const char *p = va_arg(ap, const char *);
            if (strncmp(s_line, p, strlen(p)) == 0)
                break;
        }
        va_end(ap);

        if (i < n) {
            if (line) {
                strncpy(line, s_line, line_len - 1u);
                line[line_len - 1u] = '\0';
            }
            return i;
        }
        if (is_error(s_line))
            return AT_ERROR;
        urc(s_line);
    }
}

int at_prompt(uint32_t timeout)
{
    uint32_t t0 = fota_port_millis();
    char l[AT_LINE_MAX];
    uint32_t n = 0;

    for (;;) {
        int c;
        if (expired(t0, timeout))
            return AT_TIMEOUT;
        c = at_getc(timeout - (fota_port_millis() - t0));
        if (c < 0)
            return AT_TIMEOUT;
        if (c == '>' && n == 0u)
            return AT_OK;
        if (c == '\r')
            continue;
        if (c == '\n') {
            l[n] = '\0';
            if (n && is_error(l))
                return AT_ERROR;
            if (n)
                urc(l);
            n = 0;
            continue;
        }
        if (n + 1u < sizeof l)
            l[n++] = (char)c;
    }
}

int at_expect(const char *prefix, uint32_t timeout)
{
    uint32_t t0 = fota_port_millis(), plen = (uint32_t)strlen(prefix), n = 0;
    char l[AT_LINE_MAX];

    for (;;) {
        int c;
        if (expired(t0, timeout))
            return AT_TIMEOUT;
        c = at_getc(timeout - (fota_port_millis() - t0));
        if (c < 0)
            return AT_TIMEOUT;
        if (c == '\r')
            continue;
        if (c == '\n') {
            l[n] = '\0';
            if (n && is_error(l))
                return AT_ERROR;
            if (n && strcmp(l, "OK") != 0)
                urc(l);
            n = 0;
            continue;
        }
        if (n + 1u < sizeof l)
            l[n++] = (char)c;
        if (n == plen && memcmp(l, prefix, plen) == 0)
            return AT_OK;
    }
}

void at_escape(char *dst, uint32_t dst_len, const char *s)
{
    uint32_t n = 0;

    while (*s && n + 2u < dst_len) {
        if (*s == '"' || *s == '\\' || *s == ',')
            dst[n++] = '\\';
        dst[n++] = *s++;
    }
    dst[n] = '\0';
}

/* ---- cellular helpers ------------------------------------------------------ */

int modem_sync(uint32_t timeout)
{
    uint32_t t0 = fota_port_millis();

    while (!expired(t0, timeout)) {
        at_flush();
        if (at_cmd(300, "AT") == AT_OK)
            return AT_OK;
        fota_port_delay(200);
    }
    return AT_TIMEOUT;
}

int modem_power_on(uint32_t pulse_ms, uint32_t boot_ms)
{
    if (modem_sync(1500) == AT_OK)
        return AT_OK;

    if (fota_port_has_pin(FOTA_PIN_MODEM_RESET)) {
        fota_port_pin(FOTA_PIN_MODEM_RESET, FOTA_MODEM_RESET_ACTIVE_LEVEL);
        fota_port_delay(300);
        fota_port_pin(FOTA_PIN_MODEM_RESET, !FOTA_MODEM_RESET_ACTIVE_LEVEL);
        if (modem_sync(boot_ms) == AT_OK)
            return AT_OK;
    }
    if (fota_port_has_pin(FOTA_PIN_MODEM_PWRKEY)) {
        FOTA_LOG("modem: no answer, pulsing PWRKEY\r\n");
        fota_port_pin(FOTA_PIN_MODEM_PWRKEY, FOTA_MODEM_PWRKEY_ACTIVE_LEVEL);
        fota_port_delay(pulse_ms);
        fota_port_pin(FOTA_PIN_MODEM_PWRKEY, !FOTA_MODEM_PWRKEY_ACTIVE_LEVEL);
        if (modem_sync(boot_ms) == AT_OK)
            return AT_OK;
    }
    FOTA_LOG("modem: not responding, check power, baud rate and TX/RX\r\n");
    return AT_TIMEOUT;
}

int modem_sim_ready(void)
{
    char resp[48];
    int i;

    for (i = 0; i < 10; i++) {
        if (at_query(resp, sizeof resp, "+CPIN:", 5000, "AT+CPIN?") == AT_OK) {
            if (strstr(resp, "READY"))
                return AT_OK;
            if (strstr(resp, "SIM PIN") && FOTA_MODEM_SIM_PIN[0]) {
                at_cmd(5000, "AT+CPIN=\"%s\"", FOTA_MODEM_SIM_PIN);
                fota_port_delay(3000);
                continue;
            }
            FOTA_LOG("modem: SIM state %s\r\n", resp);
            return AT_ERROR;
        }
        fota_port_delay(1000);      /* SIM may not be read yet right after boot */
    }
    FOTA_LOG("modem: SIM not detected\r\n");
    return AT_ERROR;
}

static int reg_ok(const char *query, const char *prefix)
{
    char resp[64];
    const char *p;

    if (at_query(resp, sizeof resp, prefix, 3000, "%s", query) != AT_OK)
        return 0;
    p = strchr(resp, ',');          /* "+CREG: <n>,<stat>[,...]" */
    if (p == NULL)
        return 0;
    return p[1] == '1' || p[1] == '5';
}

int modem_registered(uint32_t timeout)
{
    uint32_t t0 = fota_port_millis();

    while (!expired(t0, timeout)) {
        if (reg_ok("AT+CEREG?", "+CEREG:") || reg_ok("AT+CGREG?", "+CGREG:") ||
            reg_ok("AT+CREG?", "+CREG:"))
            return AT_OK;
        fota_port_delay(2000);
    }
    FOTA_LOG("modem: not registered, check antenna and SIM\r\n");
    return AT_TIMEOUT;
}

#endif
