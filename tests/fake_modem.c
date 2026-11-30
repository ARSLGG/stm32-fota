/*
 * Fake AT modules for host tests. They answer the commands the drivers send
 * the way the real modules do (per their AT manuals) and carry the TCP
 * traffic over a real socket to tests/fota_server.py.
 */
#include <errno.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include "fota.h"
#include "sim.h"

#if FOTA_NET != FOTA_NET_NONE && FOTA_NET != FOTA_NET_W5500

static char     s_line[512];
static uint32_t s_len;
static uint32_t s_data_left;        /* bytes still expected after a '>' prompt */
static int      s_fd = -1;
static int      s_closed_reported;
static int      s_espat_v1;          /* answer CIPRECVDATA in the old format */

static void out(const void *d, uint32_t n)
{
    const uint8_t *p = d;
    while (n--)
        fota_at_rx(*p++);
}

static void say(const char *fmt, ...)
{
    char b[600];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    out("\r\n", 2);
    out(b, (uint32_t)n);
    out("\r\n", 2);
}

static void ok(void) { say("OK"); }

static void sock_close(void)
{
    if (s_fd >= 0)
        close(s_fd);
    s_fd = -1;
}

static int sock_open(const char *args)
{
    char host[128];
    unsigned port = 0;
    const char *q1, *q2;

    /* host is the first quoted string that is not "TCP"/"SSL" */
    q1 = strstr(args, "\"TCP\",\"");
    if (!q1)
        return -1;
    q1 += 7;
    q2 = strchr(q1, '"');
    if (!q2 || (size_t)(q2 - q1) >= sizeof host)
        return -1;
    memcpy(host, q1, (size_t)(q2 - q1));
    host[q2 - q1] = 0;
    q2++;
    while (*q2 == ',' || *q2 == '"')
        q2++;
    port = (unsigned)strtoul(q2, NULL, 10);
    sock_close();
    s_fd = sim_tcp_connect(host, (uint16_t)port);
    s_closed_reported = 0;
    return s_fd >= 0 ? 0 : -1;
}

static int sock_avail(int *peer_closed)
{
    int n = 0;
    struct pollfd pfd = { s_fd, POLLIN, 0 };

    *peer_closed = 0;
    if (s_fd < 0) {
        *peer_closed = 1;
        return 0;
    }
    poll(&pfd, 1, 5);
    ioctl(s_fd, FIONREAD, &n);
    if (n == 0 && (pfd.revents & (POLLIN | POLLHUP))) {
        char c;
        if (recv(s_fd, &c, 1, MSG_PEEK) == 0)
            *peer_closed = 1;
    }
    return n;
}

static uint32_t sock_read(uint8_t *buf, uint32_t max)
{
    int closed;
    int n = sock_avail(&closed);
    ssize_t r;

    if (n <= 0)
        return 0;
    if ((uint32_t)n > max)
        n = (int)max;
    r = recv(s_fd, buf, (size_t)n, 0);
    return r > 0 ? (uint32_t)r : 0;
}

static void data_done(void);

void fake_modem_reset(void)
{
    s_len = 0;
    s_data_left = 0;
    s_espat_v1 = getenv("FAKE_ESPAT_V1") != NULL;
}

static uint32_t num_after(const char *cmd, const char *prefix, int index)
{
    const char *p = cmd + strlen(prefix);
    while (index-- > 0) {
        p = strchr(p, ',');
        if (!p)
            return 0;
        p++;
    }
    return (uint32_t)strtoul(p, NULL, 10);
}

/* ---------------------------------------------------------------------------- */

static void common(const char *c)
{
    if (!strcmp(c, "AT+CPIN?")) {
        say("+CPIN: READY");
        ok();
    } else if (!strcmp(c, "AT+CEREG?")) {
        say("+CEREG: 0,1");
        ok();
    } else {
        ok();
    }
}

#if FOTA_NET == FOTA_NET_QUECTEL

static void command(const char *c)
{
    if (!strcmp(c, "AT+QIACT?")) {
        ok();                                   /* not active yet */
    } else if (!strncmp(c, "AT+QIOPEN=", 10)) {
        ok();
        say("+QIOPEN: 0,%d", sock_open(c) == 0 ? 0 : 565);
    } else if (!strncmp(c, "AT+QISEND=", 10)) {
        s_data_left = num_after(c, "AT+QISEND=", 1);
        out("> ", 2);
    } else if (!strncmp(c, "AT+QIRD=", 8)) {
        uint8_t buf[2048];
        uint32_t want = num_after(c, "AT+QIRD=", 1), got;
        int closed;
        if (want > sizeof buf)
            want = sizeof buf;
        got = sock_read(buf, want);
        say("+QIRD: %u", got);
        out(buf, got);
        say("");
        ok();
        if (!got && sock_avail(&closed) == 0 && closed && !s_closed_reported) {
            s_closed_reported = 1;
            say("+QIURC: \"closed\",0");
        }
    } else if (!strncmp(c, "AT+QICLOSE", 10)) {
        sock_close();
        ok();
    } else {
        common(c);
    }
}

static void data_done(void) { say("SEND OK"); }

#elif FOTA_NET == FOTA_NET_SIM800

static void command(const char *c)
{
    if (!strcmp(c, "AT+CEREG?")) {
        say("ERROR");                           /* 2G module */
    } else if (!strcmp(c, "AT+CGREG?")) {
        say("+CGREG: 0,5");
        ok();
    } else if (!strcmp(c, "AT+CIPSHUT")) {
        sock_close();
        say("SHUT OK");
    } else if (!strcmp(c, "AT+CIFSR")) {
        say("10.64.12.7");
    } else if (!strncmp(c, "AT+CIPSTART=", 12)) {
        ok();
        say(sock_open(c) == 0 ? "CONNECT OK" : "CONNECT FAIL");
    } else if (!strncmp(c, "AT+CIPSEND=", 11)) {
        s_data_left = num_after(c, "AT+CIPSEND=", 0);
        out("\r\n> ", 4);
    } else if (!strcmp(c, "AT+CIPRXGET=4")) {
        int closed, n = sock_avail(&closed);
        if (n == 0 && closed && !s_closed_reported) {
            s_closed_reported = 1;
            say("CLOSED");
        }
        say("+CIPRXGET: 4,%d", n);
        ok();
    } else if (!strncmp(c, "AT+CIPRXGET=2,", 14)) {
        uint8_t buf[2048];
        uint32_t want = num_after(c, "AT+CIPRXGET=2,", 0), got;
        int closed;
        if (want > sizeof buf)
            want = sizeof buf;
        got = sock_read(buf, want);
        say("+CIPRXGET: 2,%u,%d", got, sock_avail(&closed));
        out(buf, got);
        ok();
    } else if (!strncmp(c, "AT+CIPCLOSE", 11)) {
        sock_close();
        say("CLOSE OK");
    } else {
        common(c);
    }
}

static void data_done(void) { say("SEND OK"); }

#elif FOTA_NET == FOTA_NET_SIM7600

static void command(const char *c)
{
    if (!strcmp(c, "AT+NETOPEN?")) {
        say("+NETOPEN: 0");
        ok();
    } else if (!strcmp(c, "AT+NETOPEN")) {
        ok();
        say("+NETOPEN: 0");
    } else if (!strncmp(c, "AT+CIPOPEN=", 11)) {
        ok();
        say("+CIPOPEN: 0,%d", sock_open(c) == 0 ? 0 : 4);
    } else if (!strncmp(c, "AT+CIPSEND=0,", 13)) {
        s_data_left = num_after(c, "AT+CIPSEND=0,", 0);
        out("\r\n>", 3);
    } else if (!strcmp(c, "AT+CIPRXGET=4,0")) {
        int closed, n = sock_avail(&closed);
        say("+CIPRXGET: 4,0,%d", n);
        ok();
        if (n == 0 && closed && !s_closed_reported) {
            s_closed_reported = 1;
            say("+IPCLOSE: 0,1");
        }
    } else if (!strncmp(c, "AT+CIPRXGET=2,0,", 16)) {
        uint8_t buf[2048];
        uint32_t want = num_after(c, "AT+CIPRXGET=2,0,", 0), got;
        int closed;
        if (want > sizeof buf)
            want = sizeof buf;
        got = sock_read(buf, want);
        say("+CIPRXGET: 2,0,%u,%d", got, sock_avail(&closed));
        out(buf, got);
        ok();
    } else if (!strncmp(c, "AT+CIPCLOSE=0", 13)) {
        if (s_fd >= 0) {
            sock_close();
            ok();
            say("+CIPCLOSE: 0,0");
        } else {
            say("ERROR");
        }
    } else {
        common(c);
    }
}

static void data_done(void) { ok(); say("+CIPSEND: 0,1,1"); }

#elif FOTA_NET == FOTA_NET_ESPAT

static int s_joined;

static void command(const char *c)
{
    if (!strcmp(c, "AT+CWJAP?")) {
        say(s_joined ? "+CWJAP:\"" FOTA_WIFI_SSID "\"" : "No AP");
        ok();
    } else if (!strncmp(c, "AT+CWJAP=", 9)) {
        /* the driver must escape quotes, commas and backslashes */
        if (strcmp(c, "AT+CWJAP=\"lab\\, \\\"5G\\\"\",\"pass\\\\word\"") != 0) {
            say("+CWJAP:1");
            say("FAIL");
            return;
        }
        s_joined = 1;
        say("WIFI CONNECTED");
        say("WIFI GOT IP");
        ok();
    } else if (!strncmp(c, "AT+CIPSTART=", 12)) {
        if (sock_open(c) == 0) {
            say("CONNECT");
            ok();
        } else {
            say("ERROR");
            say("CLOSED");
        }
    } else if (!strncmp(c, "AT+CIPSEND=", 11)) {
        s_data_left = num_after(c, "AT+CIPSEND=", 0);
        ok();
        out("\r\n>", 3);
    } else if (!strcmp(c, "AT+CIPRECVLEN?")) {
        int closed, n = sock_avail(&closed);
        say("+CIPRECVLEN:%d", n);
        ok();
        if (n == 0 && closed && !s_closed_reported) {
            s_closed_reported = 1;
            say("CLOSED");
        }
    } else if (!strncmp(c, "AT+CIPRECVDATA=", 15)) {
        uint8_t buf[2048];
        char hdr[48];
        uint32_t want = num_after(c, "AT+CIPRECVDATA=", 0), got;
        int n;
        if (want > sizeof buf)
            want = sizeof buf;
        got = sock_read(buf, want);
        n = s_espat_v1 ? snprintf(hdr, sizeof hdr, "+CIPRECVDATA,%u:", got)
                       : snprintf(hdr, sizeof hdr, "+CIPRECVDATA:%u,", got);
        out("\r\n", 2);
        out(hdr, (uint32_t)n);
        out(buf, got);
        say("OK");
    } else if (!strcmp(c, "AT+CIPCLOSE")) {
        if (s_fd >= 0) {
            sock_close();
            say("CLOSED");
            ok();
        } else {
            say("ERROR");
        }
    } else {
        common(c);
    }
}

static void data_done(void) { say("Recv %u bytes", 0u); say("SEND OK"); }

#endif

void fake_modem_rx(const uint8_t *data, uint32_t len)
{
    while (len--) {
        uint8_t c = *data++;

        if (s_data_left) {
            if (s_fd >= 0)
                send(s_fd, &c, 1, 0);
            if (--s_data_left == 0)
                data_done();
            continue;
        }
        if (c == '\r') {
            s_line[s_len] = 0;
            if (s_len)
                command(s_line);
            s_len = 0;
            continue;
        }
        if (c == '\n')
            continue;
        if (s_len + 1 < sizeof s_line)
            s_line[s_len++] = (char)c;
    }
}

#endif
